#ifndef mozilla_AdblockWrapper_h
#define mozilla_AdblockWrapper_h

#include "adblock_ffi.h"
#include "mozilla/Maybe.h"
#include "nsCOMPtr.h"
#include "nsString.h"
#include "nsTArray.h"

namespace mozilla {

struct AdblockResult {
  bool matched;
  bool important;
  Maybe<nsCString> redirect;
  Maybe<nsCString> exception;
  Maybe<nsCString> filter;
};

struct AdblockCosmeticResources {
  nsTArray<nsCString> hideSelectors;
  nsTArray<nsCString> styleSelectors;
  nsTArray<nsCString> exceptions;
  Maybe<nsCString> injectedScript;
  bool generichide;
};

class AdblockWrapper final {
 public:
  AdblockWrapper() : mEngine(nullptr) {}

  ~AdblockWrapper() {
    if (mEngine) {
      adblock_engine_destroy(mEngine);
      mEngine = nullptr;
    }
  }

  nsresult Init() { return adblock_engine_new(&mEngine); }

  nsresult InitFromRules(const nsTArray<nsCString>& aRules) {
    return adblock_engine_from_rules(&aRules, &mEngine);
  }

  nsresult CheckNetworkRequest(const nsACString& aUrl,
                               const nsACString& aSourceUrl,
                               const nsACString& aRequestType,
                               AdblockResult& aResult) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }

    bool matched = false;
    bool important = false;
    nsCString redirect;
    nsCString exception;
    nsCString filter;

    nsresult rv = adblock_engine_check_network_request(
        mEngine, &aUrl, &aSourceUrl, &aRequestType, &matched, &important,
        &redirect, &exception, &filter);

    if (NS_SUCCEEDED(rv)) {
      aResult.matched = matched;
      aResult.important = important;

      if (!redirect.IsEmpty()) {
        aResult.redirect = Some(redirect);
      }
      if (!exception.IsEmpty()) {
        aResult.exception = Some(exception);
      }
      if (!filter.IsEmpty()) {
        aResult.filter = Some(filter);
      }
    }

    return rv;
  }

  nsresult GetCspDirectives(const nsACString& aUrl,
                            const nsACString& aSourceUrl,
                            const nsACString& aRequestType, nsACString& aCsp) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }

    nsCString csp;
    nsresult rv = adblock_engine_get_csp_directives(mEngine, &aUrl, &aSourceUrl,
                                                    &aRequestType, &csp);

    if (NS_SUCCEEDED(rv) && !csp.IsEmpty()) {
      aCsp = csp;
    }

    return rv;
  }

  nsresult GetUrlCosmeticResources(const nsACString& aUrl,
                                   AdblockCosmeticResources& aResources) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }

    nsTArray<nsCString> hideSelectors;
    nsTArray<nsCString> exceptions;
    nsCString injectedScript;
    bool generichide = false;

    nsresult rv = adblock_engine_url_cosmetic_resources(
        mEngine, &aUrl, &hideSelectors, &exceptions, &injectedScript,
        &generichide);

    if (NS_SUCCEEDED(rv)) {
      aResources.hideSelectors = std::move(hideSelectors);
      aResources.exceptions = std::move(exceptions);
      if (!injectedScript.IsEmpty()) {
        aResources.injectedScript = Some(injectedScript);
      }
      aResources.generichide = generichide;
    }

    return rv;
  }

  nsresult GetHiddenClassIdSelectors(const nsTArray<nsCString>& aClasses,
                                     const nsTArray<nsCString>& aIds,
                                     const nsTArray<nsCString>& aExceptions,
                                     nsTArray<nsCString>& aSelectors) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }

    return adblock_engine_hidden_class_id_selectors(mEngine, &aClasses, &aIds,
                                                    &aExceptions, &aSelectors);
  }

  nsresult UseTags(const nsTArray<nsCString>& aTags) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }
    return adblock_engine_use_tags(mEngine, &aTags);
  }

  nsresult EnableTags(const nsTArray<nsCString>& aTags) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }
    return adblock_engine_enable_tags(mEngine, &aTags);
  }

  nsresult DisableTags(const nsTArray<nsCString>& aTags) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }
    return adblock_engine_disable_tags(mEngine, &aTags);
  }

  nsresult TagExists(const nsACString& aTag, bool& aExists) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }
    return adblock_engine_tag_exists(mEngine, &aTag, &aExists);
  }

  nsresult Serialize(nsTArray<uint8_t>& aData) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }
    return adblock_engine_serialize(mEngine, &aData);
  }

  nsresult Deserialize(const nsTArray<uint8_t>& aData) {
    if (!mEngine) {
      return NS_ERROR_NOT_INITIALIZED;
    }
    return adblock_engine_deserialize(mEngine, &aData);
  }

 private:
  AdblockEngine* mEngine;

  AdblockWrapper(const AdblockWrapper&) = delete;
  AdblockWrapper& operator=(const AdblockWrapper&) = delete;
};

}  // namespace mozilla

#endif  // mozilla_AdblockWrapper_h
