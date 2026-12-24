module;
#include <rstd/macro.hpp>
export module lihttpto:cache;
export import :header;
export import :message;
export import :date;
export import :validator;
using namespace rstd::prelude;
using namespace rstd::literals;

export namespace lihttpto
{
auto delta_seconds(ref<str> text) noexcept(! rstd::panic_::can_unwind) -> Option<i64> {
    if (text.is_empty()) return None();
    i64 value {};
    for (auto byte : text.as_bytes()) {
        if (byte < u8('0') || byte > u8('9')) return None();
        value =
            rstd::min(i64(2147483648ll), value * i64(10) + i64((byte - u8('0')).to_primitive()));
    }
    return Some(value);
}
auto response_age(const Headers& headers) noexcept(! rstd::panic_::can_unwind)
    -> Result<Option<u64>, HeaderError> {
    for (auto field : headers.get_all("age"_str)) {
        auto  text = rstd_try(field->to_str());
        usize end;
        while (end < text.len() && text.as_bytes()[end] != u8(',')) ++end;
        auto parsed = delta_seconds(text.get(usize(), end).unwrap().trim_ascii());
        if (parsed.is_none()) return Err(HeaderError::InvalidValue());
        return Ok(Some(u64(parsed->to_primitive())));
    }
    return Ok<Option<u64>>(None());
}
auto header_text(const Headers& headers, ref<str> name) noexcept -> Option<ref<str>> {
    auto value = headers.get_unique_text(name);
    return value.is_ok() ? *value : None<ref<str>>();
}
struct CacheControl {
    bool no_store {}, no_cache {}, only_if_cached {}, must_revalidate {}, must_understand {},
        private_response {}, public_response {}, invalid {};
    Option<i64>         max_age, min_fresh;
    Option<Option<i64>> max_stale;
    static auto parse(const Headers& headers) noexcept(! rstd::panic_::can_unwind) -> CacheControl {
        CacheControl result;
        for (auto field : headers.get_all("cache-control"_str)) {
            auto text = field->to_str();
            if (text.is_err()) {
                result.invalid = true;
                continue;
            }
            auto  bytes = text->as_bytes();
            usize start {};
            while (start < bytes.len()) {
                usize end = start;
                bool  quoted {}, escaped {};
                while (end < bytes.len()) {
                    auto byte = bytes[end];
                    if (! escaped && byte == u8('"')) quoted = ! quoted;
                    if (! quoted && byte == u8(',')) break;
                    escaped = quoted && ! escaped && byte == u8('\\');
                    ++end;
                }
                if (quoted) result.invalid = true;
                auto  directive = text->get(start, end).unwrap().trim_ascii();
                usize equal {};
                while (equal < directive.len() && directive.as_bytes()[equal] != u8('=')) ++equal;
                auto name = directive.get(usize(), equal).unwrap().trim_ascii().as_bytes();
                auto value =
                    equal < directive.len()
                        ? directive.get(equal + usize(1), directive.len()).unwrap().trim_ascii()
                        : ""_str;
                if (value.len() >= usize(2) && value.as_bytes()[usize()] == u8('"') &&
                    value.as_bytes()[value.len() - usize(1)] == u8('"'))
                    value = value.get(usize(1), value.len() - usize(1)).unwrap();
                if (ascii_equal(name, "no-store"_str))
                    result.no_store = true;
                else if (ascii_equal(name, "no-cache"_str))
                    result.no_cache = true;
                else if (ascii_equal(name, "only-if-cached"_str))
                    result.only_if_cached = true;
                else if (ascii_equal(name, "must-revalidate"_str))
                    result.must_revalidate = true;
                else if (ascii_equal(name, "must-understand"_str))
                    result.must_understand = true;
                else if (ascii_equal(name, "private"_str))
                    result.private_response = true;
                else if (ascii_equal(name, "public"_str))
                    result.public_response = true;
                else if (ascii_equal(name, "max-stale"_str)) {
                    auto parsed = delta_seconds(value);
                    if (result.max_stale.is_some() || (equal < directive.len() && parsed.is_none()))
                        result.invalid = true;
                    else
                        result.max_stale = Some(parsed);
                } else if (ascii_equal(name, "max-age"_str) || ascii_equal(name, "min-fresh"_str)) {
                    auto  parsed = delta_seconds(value);
                    auto& target =
                        ascii_equal(name, "max-age"_str) ? result.max_age : result.min_fresh;
                    if (target.is_some() || parsed.is_none())
                        result.invalid = true;
                    else
                        target = parsed;
                }
                start = end + usize(1);
            }
        }
        if (! headers.contains("cache-control"_str))
            for (auto field : headers.get_all("pragma"_str)) {
                auto tokens = field->tokens();
                if (tokens.is_ok())
                    for (auto& token : *tokens) {
                        token.as_mut_str().make_ascii_lowercase();
                        if (token == "no-cache"_str) result.no_cache = true;
                    }
            }
        return result;
    }
};
struct CacheFields {
    CacheControl                                           control;
    Option<i64>                                            date, expires, last_modified;
    i64                                                    age {};
    Option<rstd::string::SmallStr>                         etag;
    Vec<rstd::string::SmallStr, rstd::alloc::ArcAllocator> vary;
    bool                                                   reusable { true };
    bool                                                   invalid_expires {};
    auto clone() const -> CacheFields { return clone_in(vary.allocator()); }
    auto clone_in(const rstd::alloc::ArcAllocator& allocator) const -> CacheFields {
        auto names = decltype(vary)::with_capacity_in(vary.len(), allocator.clone());
        for (const auto& name : vary)
            names.push(rstd::string::SmallStr::make_in(name.as_str(), allocator.clone()));
        Option<rstd::string::SmallStr> tag;
        if (etag) tag = Some(rstd::string::SmallStr::make_in(etag->as_str(), allocator.clone()));
        return { control,           date,     expires,        last_modified, age, rstd::move(tag),
                 rstd::move(names), reusable, invalid_expires };
    }
    static auto parse(const Headers& headers) -> CacheFields { return parse_in(headers, {}); }
    static auto parse_in(const Headers& headers, const rstd::alloc::ArcAllocator& allocator)
        -> CacheFields {
        CacheFields result;
        result.vary    = decltype(vary)::make_in(allocator.clone());
        result.control = CacheControl::parse(headers);
        for (auto name : array<ref<str>, 3> { "date"_str, "expires"_str, "last-modified"_str }) {
            auto value  = header_text(headers, name);
            auto parsed = value.is_some() ? http_date(*value) : None<i64>();
            if (name == "date"_str)
                result.date = parsed;
            else if (name == "expires"_str) {
                result.expires         = parsed;
                result.invalid_expires = headers.contains(name) && parsed.is_none();
            } else
                result.last_modified = parsed;
        }
        auto age = response_age(headers);
        if (age.is_err())
            result.reusable = false;
        else if (age->is_some())
            result.age = i64((**age).to_primitive());
        if (auto value = header_text(headers, "etag"_str); value.is_some()) {
            auto tag = value->trim_ascii();
            if (EntityTag::parse(tag.as_bytes()).is_ok())
                result.etag = Some(rstd::string::SmallStr::make_in(tag, allocator.clone()));
        }
        for (auto field : headers.get_all("vary"_str)) {
            auto tokens = field->tokens();
            if (tokens.is_err()) {
                result.reusable = false;
                continue;
            }
            for (auto& token : *tokens) {
                token.as_mut_str().make_ascii_lowercase();
                if (token == "*"_str) result.reusable = false;
                result.vary.push(
                    rstd::string::SmallStr::make_in(token.as_str(), allocator.clone()));
            }
        }
        if (result.control.no_store || result.control.must_understand || result.control.invalid)
            result.reusable = false;
        return result;
    }
};
struct CachePolicy {
    lihttpto::CacheFields fields;
    i64                   request_time {}, response_time {}, date_anchor {};
    static auto
    make(const lihttpto::Headers& headers, i64 requested, i64 received, Option<i64> anchor = None())
        -> CachePolicy {
        return make_in(headers, {}, requested, received, anchor);
    }
    static auto make_in(const lihttpto::Headers&         headers,
                        const rstd::alloc::ArcAllocator& allocator,
                        i64                              requested,
                        i64                              received,
                        Option<i64>                      anchor = None()) -> CachePolicy {
        return { CacheFields::parse_in(headers, allocator),
                 requested,
                 received,
                 anchor.is_some() ? *anchor : received };
    }
    auto age(i64 now) const noexcept(! rstd::panic_::can_unwind) -> i64 {
        auto apparent = rstd::cmp::max(
            i64(), response_time - (fields.date.is_some() ? *fields.date : date_anchor));
        auto initial = rstd::cmp::max(
            apparent, fields.age + rstd::cmp::max(i64(), response_time - request_time));
        return initial + rstd::cmp::max(i64(), now - response_time);
    }
    auto lifetime(bool heuristic = false) const noexcept(! rstd::panic_::can_unwind) -> i64 {
        if (fields.control.max_age.is_some()) return *fields.control.max_age;
        auto date = fields.date.is_some() ? *fields.date : date_anchor;
        if (fields.expires.is_some()) return rstd::cmp::max(i64(), *fields.expires - date);
        if (heuristic && ! fields.invalid_expires && fields.last_modified.is_some() &&
            *fields.last_modified < date)
            return rstd::cmp::min(i64(7 * 24 * 60 * 60), (date - *fields.last_modified) / i64(10));
        return i64();
    }
    auto fresh(i64 now, const lihttpto::CacheControl& request, bool heuristic = false) const
        noexcept(! rstd::panic_::can_unwind) -> bool {
        if (! fields.reusable || fields.control.no_cache || request.no_cache || request.no_store ||
            request.invalid || now < response_time)
            return false;
        auto limit = lifetime(heuristic);
        if (request.max_age.is_some()) limit = rstd::min(limit, *request.max_age);
        return age(now) + (request.min_fresh.is_some() ? *request.min_fresh : i64()) < limit;
    }
    auto accepts_stale(i64 now, const lihttpto::CacheControl& request, bool heuristic = false) const
        noexcept(! rstd::panic_::can_unwind) -> bool {
        if (! fields.reusable || fields.control.no_cache || fields.control.must_revalidate ||
            request.no_cache || request.no_store || request.invalid ||
            request.min_fresh.is_some() || request.max_stale.is_none() || now < response_time)
            return false;
        auto current_age = age(now);
        if (request.max_age.is_some() && current_age >= *request.max_age) return false;
        auto stale_for = current_age - lifetime(heuristic);
        return stale_for >= i64() &&
               (request.max_stale->is_none() || stale_for <= **request.max_stale);
    }
    template<class Equal>
    auto matches_request(Equal equal) const noexcept(! rstd::panic_::can_unwind && requires {
        { equal(rstd::mtp::declval<ref<str>>()) } noexcept -> rstd::mtp::same_as<bool>;
    }) -> bool {
        if (! fields.reusable || ! equal("authorization"_str)) return false;
        for (const auto& name : fields.vary)
            if (! equal(name.as_str())) return false;
        return true;
    }
};

auto cache_response_headers(const Headers& incoming) -> Headers {
    auto headers = incoming.clone();
    for (auto value : incoming.get_all("connection"_str)) {
        auto names = value->tokens();
        if (names.is_ok())
            for (const auto& name : *names) headers.remove(name.as_str());
    }
    for (auto name : array<ref<str>, 10> { "connection"_str,
                                           "keep-alive"_str,
                                           "proxy-connection"_str,
                                           "proxy-authenticate"_str,
                                           "proxy-authentication-info"_str,
                                           "proxy-authorization"_str,
                                           "te"_str,
                                           "trailer"_str,
                                           "transfer-encoding"_str,
                                           "upgrade"_str })
        headers.remove(name);
    return headers;
}

auto merge_not_modified(const Headers& stored, const Headers& update) -> Headers {
    auto result  = cache_response_headers(stored);
    auto headers = cache_response_headers(update);
    for (const auto& field : headers) {
        auto name = field.name.as_str();
        if (field.name.matches("content-length"_str) ||
            field.name.matches("content-encoding"_str) || field.name.matches("content-range"_str))
            continue;
        result.remove(name);
        for (auto value : headers.get_all(name))
            result.push(Header::make(name, value->as_slice()).unwrap());
    }
    return result;
}
} // namespace lihttpto
