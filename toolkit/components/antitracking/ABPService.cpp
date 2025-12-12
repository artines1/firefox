/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* vim: set ts=8 sts=2 et sw=2 tw=80: */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "ABPService.h"

#include "MainThreadUtils.h"
#include "mozilla/AdblockWrapper.h"
#include "mozilla/ClearOnShutdown.h"
#include "mozilla/Components.h"
#include "mozilla/Monitor.h"
#include "mozilla/MozPromise.h"
#include "mozilla/Services.h"
#include "mozilla/StaticMutex.h"
#include "mozilla/StaticPtr.h"
#include "nsIAsyncShutdown.h"
#include "nsIChannel.h"
#include "nsIObserverService.h"
#include "nsIStreamLoader.h"
#include "nsIURI.h"
#include "nsNetUtil.h"
#include "nsContentUtils.h"

namespace mozilla {

StaticRefPtr<ABPService> ABPService::sInstance;
StaticMutex ABPService::sInstanceMutex;

NS_IMPL_ISUPPORTS(ABPService, nsIObserver, nsIAsyncShutdownBlocker)

ABPService::ABPService()
    : mMonitor("ABPService::mMonitor"),
      mLock("ABPService::mLock"),
      mInitialized(false),
      mShuttingDown(false) {}

ABPService::~ABPService() = default;

already_AddRefed<ABPService> ABPService::GetInstance() {
  StaticMutexAutoLock lock(sInstanceMutex);

  if (!sInstance) {
    sInstance = new ABPService();
    ClearOnShutdown(&sInstance);
  }

  RefPtr<ABPService> service = sInstance;
  return service.forget();
}

nsresult ABPService::Init() {
  MOZ_ASSERT(XRE_IsParentProcess());
  AssertIsOnMainThread();

  if (mInitialized) {
    return NS_OK;
  }

  nsCOMPtr<nsIObserverService> obs = services::GetObserverService();
  NS_ENSURE_TRUE(obs, NS_ERROR_FAILURE);

  nsresult rv = obs->AddObserver(this, "profile-after-change", false);
  NS_ENSURE_SUCCESS(rv, rv);

  NS_ENSURE_SUCCESS(
      NS_CreateBackgroundTaskQueue("ABPServiceBackgroundThread",
                                   getter_AddRefs(mBackgroundThread)),
      NS_ERROR_FAILURE);

  nsCOMPtr<nsIAsyncShutdownClient> shutdownBarrier = GetAsyncShutdownBarrier();
  NS_ENSURE_TRUE(shutdownBarrier, NS_ERROR_FAILURE);

  bool closed;
  rv = shutdownBarrier->GetIsClosed(&closed);
  NS_ENSURE_TRUE(!closed, NS_ERROR_ILLEGAL_DURING_SHUTDOWN);
  NS_ENSURE_SUCCESS(rv, rv);

  rv = shutdownBarrier->AddBlocker(
      this, NS_LITERAL_STRING_FROM_CSTRING(__FILE__), __LINE__, u""_ns);
  NS_ENSURE_SUCCESS(rv, rv);

  return NS_OK;
}

NS_IMETHODIMP
ABPService::Observe(nsISupports* aSubject, const char* aTopic,
                    const char16_t* aData) {
  if (strcmp(aTopic, "profile-after-change") == 0) {
    nsresult rv = InitializeEngine();
    NS_ENSURE_SUCCESS(rv, rv);
  }

  return NS_OK;
}

class FilterListLoader final : public nsIStreamLoaderObserver {
 public:
  NS_DECL_THREADSAFE_ISUPPORTS

  explicit FilterListLoader(ABPService* aService) : mService(aService) {}

  NS_IMETHOD
  OnStreamComplete(nsIStreamLoader* aLoader, nsISupports* aCtxt,
                   nsresult aStatus, uint32_t aResultLength,
                   const uint8_t* aResult) override {
    MOZ_ASSERT(NS_IsMainThread());

    if (NS_FAILED(aStatus)) {
      mPromiseHolder.RejectIfExists(aStatus, __func__);
      return aStatus;
    }

    nsAutoCString content(reinterpret_cast<const char*>(aResult),
                          aResultLength);

    nsTArray<nsCString> rules;
    for (const auto& line : content.Split('\n')) {
      if (!line.IsEmpty()) {
        rules.AppendElement(line);
      }
    }

    nsresult rv = mService->AppendFilterRules(rules);
    if (NS_FAILED(rv)) {
      mPromiseHolder.RejectIfExists(rv, __func__);
      return rv;
    }

    // Resolve the promise.
    mPromiseHolder.ResolveIfExists(true, __func__);

    return NS_OK;
  }

  RefPtr<GenericPromise> Load(const nsACString& aURL) {
    MOZ_ASSERT(NS_IsMainThread());

    nsCOMPtr<nsIURI> uri;
    nsresult rv = NS_NewURI(getter_AddRefs(uri), aURL);
    NS_ENSURE_SUCCESS(rv, GenericPromise::CreateAndReject(rv, __func__));

    nsCOMPtr<nsIChannel> channel;
    rv = NS_NewChannel(getter_AddRefs(channel), uri,
                       nsContentUtils::GetSystemPrincipal(),
                       nsILoadInfo::SEC_ALLOW_CROSS_ORIGIN_SEC_CONTEXT_IS_NULL,
                       nsIContentPolicy::TYPE_OTHER);
    NS_ENSURE_SUCCESS(rv, GenericPromise::CreateAndReject(rv, __func__));

    nsCOMPtr<nsIStreamLoader> loader;
    rv = NS_NewStreamLoader(getter_AddRefs(loader), this);
    NS_ENSURE_SUCCESS(rv, GenericPromise::CreateAndReject(rv, __func__));

    rv = channel->AsyncOpen(loader);
    NS_ENSURE_SUCCESS(rv, GenericPromise::CreateAndReject(rv, __func__));

    return mPromiseHolder.Ensure(__func__);
  }

 private:
  ~FilterListLoader() = default;

  RefPtr<ABPService> mService;
  MozPromiseHolder<GenericPromise> mPromiseHolder;
};

NS_IMPL_ISUPPORTS(FilterListLoader, nsIStreamLoaderObserver)

nsresult ABPService::InitializeEngine() {
  if (mInitialized) {
    return NS_OK;
  }

  return LoadFilterLists();
}

nsresult ABPService::AppendFilterRules(
    const nsTArray<nsCString>& aFilterRules) {
  MutexAutoLock lock(mLock);

  if (!mFilterRules.AppendElements(aFilterRules, mozilla::fallible)) {
    return NS_ERROR_OUT_OF_MEMORY;
  }

  return NS_OK;
}

nsresult ABPService::LoadFilterLists() {
  nsTArray<RefPtr<GenericPromise>> promises;

  const nsTArray<nsCString> filterListURLs = {
      "chrome://global/content/easylisttable/easylist.txt"_ns,
      "chrome://global/content/easylisttable/easyprivacy.txt"_ns};

  for (const auto& url : filterListURLs) {
    RefPtr<FilterListLoader> loader = new FilterListLoader(this);
    promises.AppendElement(loader->Load(url));
  }

  GenericPromise::AllSettled(GetMainThreadSerialEventTarget(), promises)
      ->Then(
          GetMainThreadSerialEventTarget(), __func__,
          [self = RefPtr{this}](
              const GenericPromise::AllSettledPromiseType::ResolveOrRejectValue&
                  aResults) {
            self->mBackgroundThread->Dispatch(
                NS_NewRunnableFunction(
                    "ABPService::LoadFilterLists",
                    [self]() {
                      MutexAutoLock lock(self->mLock);
                      self->mEngine = MakeUnique<AdblockWrapper>();

                      nsresult rv =
                          self->mEngine->InitFromRules(self->mFilterRules);
                      if (NS_FAILED(rv)) {
                        return;
                      }

                      self->mInitialized = true;

                      MonitorAutoLock monitorLock(self->mMonitor);
                      self->mMonitor.NotifyAll();
                    }),
                NS_DISPATCH_EVENT_MAY_BLOCK);
          });

  return NS_OK;
}

RefPtr<ABPService::CheckNetworkRequestPromise>
ABPService::AsyncCheckNetworkRequest(const nsACString& aUrl,
                                     const nsACString& aSourceUrl,
                                     const nsACString& aRequestType) {
  MOZ_ASSERT(NS_IsMainThread());

  nsAutoCString url(aUrl);
  nsAutoCString sourceUrl(aSourceUrl);
  nsAutoCString requestType(aRequestType);

  auto holder = MakeUnique<MozPromiseHolder<CheckNetworkRequestPromise>>();
  RefPtr<CheckNetworkRequestPromise> promise = holder->Ensure(__func__);

  nsresult rv = mBackgroundThread->Dispatch(
      NS_NewRunnableFunction(
          "ABPService::AsyncCheckNetworkRequest",
          [self = RefPtr{this}, holder = std::move(holder),
           url = std::move(url), sourceUrl = std::move(sourceUrl),
           requestType = std::move(requestType)]() {
            MutexAutoLock lock(self->mLock);
            if (!self->mInitialized || !self->mEngine) {
              holder->RejectIfExists(NS_ERROR_NOT_INITIALIZED, __func__);
              return;
            }

            AdblockResult result;

            nsresult rv = self->mEngine->CheckNetworkRequest(
                url, sourceUrl, requestType, result);
            if (NS_FAILED(rv)) {
              holder->Reject(rv, __func__);
              return;
            }

            holder->Resolve(result, __func__);
          }),
      NS_DISPATCH_EVENT_MAY_BLOCK);

  if (NS_FAILED(rv)) {
    return CheckNetworkRequestPromise::CreateAndReject(rv, __func__);
  }

  return promise;
}

nsresult ABPService::WaitForInitialization() {
  MOZ_ASSERT(NS_IsMainThread());
  MonitorAutoLock lock(mMonitor);
  while (!mInitialized && !mShuttingDown) {
    mMonitor.Wait();
  }
  if (mShuttingDown) {
    return NS_ERROR_NOT_AVAILABLE;
  }
  return NS_OK;
}

already_AddRefed<nsIAsyncShutdownClient>
ABPService::GetAsyncShutdownBarrier() const {
  nsCOMPtr<nsIAsyncShutdownService> svc = components::AsyncShutdown::Service();
  MOZ_RELEASE_ASSERT(svc);

  nsCOMPtr<nsIAsyncShutdownClient> client;
  nsresult rv = svc->GetProfileBeforeChange(getter_AddRefs(client));
  MOZ_RELEASE_ASSERT(NS_SUCCEEDED(rv));
  MOZ_RELEASE_ASSERT(client);

  return client.forget();
}

NS_IMETHODIMP ABPService::BlockShutdown(nsIAsyncShutdownClient* aClient) {
  MOZ_ASSERT(NS_IsMainThread());

  DebugOnly<nsresult> rv = WaitForInitialization();
  NS_WARNING_ASSERTION(NS_SUCCEEDED(rv), "BlockShutdown: Init failed");

  MonitorAutoLock lock(mMonitor);
  mShuttingDown = true;

  RefPtr<ABPService> self = this;
  mBackgroundThread->Dispatch(
      NS_NewRunnableFunction(
          "ABPService::BlockShutdown",
          [self]() {
            MutexAutoLock lock(self->mLock);
            self->mEngine = nullptr;

            nsresult rv = NS_DispatchToMainThread(NS_NewRunnableFunction(
                "ABPService::BlockShutdown - mainthread callback",
                [self]() { self->Finalize(); }));
            NS_ENSURE_SUCCESS_VOID(rv);
          }),
      NS_DISPATCH_EVENT_MAY_BLOCK);

  return NS_OK;
}

void ABPService::Finalize() {
  MOZ_ASSERT(NS_IsMainThread());
  nsCOMPtr<nsIAsyncShutdownClient> asc = GetAsyncShutdownBarrier();
  MOZ_ASSERT(asc);
  DebugOnly<nsresult> rv = asc->RemoveBlocker(this);
  MOZ_ASSERT(NS_SUCCEEDED(rv));
}

NS_IMETHODIMP ABPService::GetName(nsAString& aName) {
  aName.AssignLiteral("ABPService: Shutting down");
  return NS_OK;
}

NS_IMETHODIMP ABPService::GetState(nsIPropertyBag** aState) {
  *aState = nullptr;
  return NS_OK;
}

}  // namespace mozilla
