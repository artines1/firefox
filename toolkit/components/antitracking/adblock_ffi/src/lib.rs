use adblock::Engine;
use nserror::{nsresult, NS_ERROR_FAILURE, NS_ERROR_INVALID_ARG, NS_OK};
use nsstring::{nsACString, nsCString};
use thin_vec::ThinVec;

pub struct AdblockEngine {
    engine: Engine,
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_new(out_engine: *mut *mut AdblockEngine) -> nsresult {
    if out_engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = Box::new(AdblockEngine {
        engine: Engine::default(),
    });

    *out_engine = Box::into_raw(engine);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_from_rules(
    rules: &ThinVec<nsCString>,
    out_engine: *mut *mut AdblockEngine,
) -> nsresult {
    if out_engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let rules_vec: Vec<String> = rules
        .iter()
        .map(|r| String::from_utf8_lossy(r.as_ref()).to_string())
        .collect();

    let engine = Engine::from_rules(
        rules_vec,
        adblock::lists::ParseOptions {
            ..adblock::lists::ParseOptions::default()
        },
    );

    let boxed_engine = Box::new(AdblockEngine { engine });
    *out_engine = Box::into_raw(boxed_engine);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_destroy(engine: *mut AdblockEngine) {
    if !engine.is_null() {
        drop(Box::from_raw(engine));
    }
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_check_network_request(
    engine: *const AdblockEngine,
    url: &nsACString,
    source_url: &nsACString,
    request_type: &nsACString,
    out_matched: *mut bool,
    out_important: *mut bool,
    out_redirect: *mut nsCString,
    out_exception: *mut nsCString,
    out_filter: *mut nsCString,
) -> nsresult {
    if engine.is_null() || out_matched.is_null() || out_important.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = &(*engine).engine;

    let url_str = String::from_utf8_lossy(url.as_ref()).to_string();
    let source_url_str = String::from_utf8_lossy(source_url.as_ref()).to_string();
    let request_type_str = String::from_utf8_lossy(request_type.as_ref()).to_string();

    let request = match adblock::request::Request::new(&url_str, &source_url_str, &request_type_str)
    {
        Ok(req) => req,
        Err(_) => return NS_ERROR_INVALID_ARG,
    };

    let result = engine.check_network_request(&request);

    *out_matched = result.matched;
    *out_important = result.important;

    if !out_redirect.is_null() {
        if let Some(redirect) = result.redirect {
            (*out_redirect).assign(&redirect);
        }
    }

    if !out_exception.is_null() {
        if let Some(exception) = result.exception {
            (*out_exception).assign(&exception);
        }
    }

    if !out_filter.is_null() {
        if let Some(filter) = result.filter {
            (*out_filter).assign(&filter);
        }
    }

    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_serialize(
    engine: *const AdblockEngine,
    out_data: *mut ThinVec<u8>,
) -> nsresult {
    if engine.is_null() || out_data.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = &(*engine).engine;
    let serialized = engine.serialize();

    (*out_data).extend(serialized);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_deserialize(
    engine: *mut AdblockEngine,
    data: &ThinVec<u8>,
) -> nsresult {
    if engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine_ref = &mut (*engine).engine;

    match engine_ref.deserialize(data.as_slice()) {
        Ok(_) => NS_OK,
        Err(_) => NS_ERROR_FAILURE,
    }
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_use_tags(
    engine: *mut AdblockEngine,
    tags: &ThinVec<nsCString>,
) -> nsresult {
    if engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine_ref = &mut (*engine).engine;

    let tags_vec: Vec<&str> = tags
        .iter()
        .map(|t| std::str::from_utf8(t.as_ref()).unwrap_or(""))
        .collect();

    engine_ref.use_tags(&tags_vec);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_enable_tags(
    engine: *mut AdblockEngine,
    tags: &ThinVec<nsCString>,
) -> nsresult {
    if engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine_ref = &mut (*engine).engine;

    let tags_vec: Vec<&str> = tags
        .iter()
        .map(|t| std::str::from_utf8(t.as_ref()).unwrap_or(""))
        .collect();

    engine_ref.enable_tags(&tags_vec);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_disable_tags(
    engine: *mut AdblockEngine,
    tags: &ThinVec<nsCString>,
) -> nsresult {
    if engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine_ref = &mut (*engine).engine;

    let tags_vec: Vec<&str> = tags
        .iter()
        .map(|t| std::str::from_utf8(t.as_ref()).unwrap_or(""))
        .collect();

    engine_ref.disable_tags(&tags_vec);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_tag_exists(
    engine: *const AdblockEngine,
    tag: &nsACString,
    out_exists: *mut bool,
) -> nsresult {
    if engine.is_null() || out_exists.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = &(*engine).engine;
    let tag_str = String::from_utf8_lossy(tag.as_ref()).to_string();

    *out_exists = engine.tag_exists(&tag_str);
    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_url_cosmetic_resources(
    engine: *const AdblockEngine,
    url: &nsACString,
    out_hide_selectors: *mut ThinVec<nsCString>,
    out_exceptions: *mut ThinVec<nsCString>,
    out_injected_script: *mut nsCString,
    out_generichide: *mut bool,
) -> nsresult {
    if engine.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = &(*engine).engine;
    let url_str = String::from_utf8_lossy(url.as_ref()).to_string();

    let resources = engine.url_cosmetic_resources(&url_str);

    if !out_hide_selectors.is_null() {
        for selector in resources.hide_selectors {
            (*out_hide_selectors).push(nsCString::from(selector));
        }
    }

    if !out_exceptions.is_null() {
        for exception in resources.exceptions {
            (*out_exceptions).push(nsCString::from(exception));
        }
    }

    if !out_injected_script.is_null() {
        if !resources.injected_script.is_empty() {
            (*out_injected_script).assign(&resources.injected_script);
        }
    }

    if !out_generichide.is_null() {
        *out_generichide = resources.generichide;
    }

    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_hidden_class_id_selectors(
    engine: *const AdblockEngine,
    classes: &ThinVec<nsCString>,
    ids: &ThinVec<nsCString>,
    exceptions: &ThinVec<nsCString>,
    out_selectors: *mut ThinVec<nsCString>,
) -> nsresult {
    if engine.is_null() || out_selectors.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = &(*engine).engine;

    let classes_vec: Vec<String> = classes
        .iter()
        .map(|c| String::from_utf8_lossy(c.as_ref()).to_string())
        .collect();

    let ids_vec: Vec<String> = ids
        .iter()
        .map(|i| String::from_utf8_lossy(i.as_ref()).to_string())
        .collect();

    let exceptions_set: std::collections::HashSet<String> = exceptions
        .iter()
        .map(|e| String::from_utf8_lossy(e.as_ref()).to_string())
        .collect();

    let selectors = engine.hidden_class_id_selectors(classes_vec, ids_vec, &exceptions_set);

    for selector in selectors {
        (*out_selectors).push(nsCString::from(selector));
    }

    NS_OK
}

#[no_mangle]
pub unsafe extern "C" fn adblock_engine_get_csp_directives(
    engine: *const AdblockEngine,
    url: &nsACString,
    source_url: &nsACString,
    request_type: &nsACString,
    out_csp: *mut nsCString,
) -> nsresult {
    if engine.is_null() || out_csp.is_null() {
        return NS_ERROR_INVALID_ARG;
    }

    let engine = &(*engine).engine;

    let url_str = String::from_utf8_lossy(url.as_ref()).to_string();
    let source_url_str = String::from_utf8_lossy(source_url.as_ref()).to_string();
    let request_type_str = String::from_utf8_lossy(request_type.as_ref()).to_string();

    let request = match adblock::request::Request::new(&url_str, &source_url_str, &request_type_str)
    {
        Ok(req) => req,
        Err(_) => return NS_ERROR_INVALID_ARG,
    };

    if let Some(csp) = engine.get_csp_directives(&request) {
        (*out_csp).assign(&csp);
    }

    NS_OK
}
