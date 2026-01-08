/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* vim: set ts=8 sts=2 et sw=2 tw=80: */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef mozilla_abpservice_h
#define mozilla_abpservice_h

#include "mozilla/Atomics.h"
#include "mozilla/Monitor.h"
#include "mozilla/MozPromise.h"
#include "mozilla/Mutex.h"
#include "mozilla/StaticMutex.h"
#include "mozilla/StaticPtr.h"
#include "mozilla/ThreadSafety.h"
#include "mozilla/UniquePtr.h"
#include "nsIAsyncShutdown.h"
#include "nsIObserver.h"
#include "nsISupportsImpl.h"
#include "nsCOMPtr.h"
#include "nsTArray.h"

class nsISerialEventTarget;

namespace mozilla {

struct AdblockResult;
class AdblockWrapper;

class ABPService final : public nsIObserver, public nsIAsyncShutdownBlocker {
 public:
  NS_DECL_THREADSAFE_ISUPPORTS
  NS_DECL_NSIOBSERVER
  NS_DECL_NSIASYNCSHUTDOWNBLOCKER

  using CheckNetworkRequestPromise = MozPromise<AdblockResult, nsresult, true>;

  static already_AddRefed<ABPService> GetInstance();

  [[nodiscard]] nsresult Init();

  RefPtr<CheckNetworkRequestPromise> AsyncCheckNetworkRequest(
      const nsACString& aUrl, const nsACString& aSourceUrl,
      const nsACString& aRequestType);

  bool IsInitialized() const { return mInitialized; }

  nsresult AppendFilterRules(const nsTArray<nsCString>& aFilterRules);

 private:
  ABPService();
  ~ABPService();

  [[nodiscard]] nsresult LoadFilterLists();
  [[nodiscard]] nsresult InitializeEngine();
  [[nodiscard]] nsresult WaitForInitialization();
  void Finalize();
  already_AddRefed<nsIAsyncShutdownClient> GetAsyncShutdownBarrier() const;

  static StaticRefPtr<ABPService> sInstance;
  static StaticMutex sInstanceMutex;

  mozilla::Monitor mMonitor;
  mozilla::Mutex mLock MOZ_UNANNOTATED;
  UniquePtr<AdblockWrapper> mEngine MOZ_GUARDED_BY(mLock);
  nsTArray<nsCString> mFilterRules MOZ_GUARDED_BY(mLock);
  Atomic<bool> mInitialized;
  Atomic<bool> mShuttingDown;

  nsCOMPtr<nsISerialEventTarget> mBackgroundThread;
};

}  // namespace mozilla

#endif  // mozilla_abpservice_h
