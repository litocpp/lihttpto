#include <rstd/test/gtest.hpp>
import lihttpto;
import rstd;
import rstd.json;

using namespace rstd::prelude;
using namespace rstd::literals;
using lihttpto::Url;
using rstd::json::Map;
using rstd::json::Value;
using rstd::path::PathBuf;

static_assert(rstd::mtp::noex_init_v<Url>);
static_assert(rstd::mtp::noex_move_v<Url>);
static_assert(rstd::mtp::noex_assign_move_v<Url>);

void observed_text(Map& output, ref<str> key, ref<str> value) {
    output.insert(String::make(key), Value::String(String::make(value)));
}

auto parse_observed_url(const Value& input) -> Result<Url, lihttpto::UrlError> {
    auto reference = *input.get("input"_str)->get().as_str();
    auto base_text = input.get("base"_str)->get().as_str();
    if (base_text.is_none()) return Url::parse(reference);
    auto base = Url::parse(*base_text);
    if (base.is_err()) return base;
    return base->resolve(reference);
}

auto observe_url(const Value& input) -> Value {
    Map  output;
    auto parsed = parse_observed_url(input);
    output.insert(String::make("failure"_str), Value::Bool(parsed.is_err()));
    if (parsed.is_err()) {
        observed_text(output, "error"_str, rstd::format("{}", parsed.unwrap_err()).as_str());
        return Value::Object(rstd::move(output));
    }
    const auto& url = parsed.unwrap();
    observed_text(output, "href"_str, url.as_ref());
    auto scheme = url.scheme();
    observed_text(
        output, "protocol"_str, scheme.is_some() ? rstd::format("{}:", *scheme).as_str() : ""_str);
    auto host = url.host();
    auto port = url.port();
    observed_text(output, "hostname"_str, host.is_some() ? *host : ""_str);
    observed_text(output, "port"_str, port.is_some() ? *port : ""_str);
    auto host_text = host.is_some() ? String::make(*host) : String();
    if (port.is_some()) {
        host_text.push_str(":"_str);
        host_text.push_str(*port);
    }
    observed_text(output, "host"_str, host_text.as_str());
    observed_text(output, "username"_str, url.username());
    observed_text(output, "password"_str, url.password());
    observed_text(output, "pathname"_str, url.path());
    auto query    = url.query();
    auto fragment = url.fragment();
    observed_text(output,
                  "search"_str,
                  query.is_some() && ! query->is_empty() ? rstd::format("?{}", *query).as_str()
                                                         : ""_str);
    observed_text(output,
                  "hash"_str,
                  fragment.is_some() && ! fragment->is_empty()
                      ? rstd::format("#{}", *fragment).as_str()
                      : ""_str);
    auto origin = url.origin();
    if (origin.is_ok())
        observed_text(output, "origin"_str, origin->serialize().as_str());
    else
        observed_text(output, "origin_error"_str, rstd::format("{}", origin.unwrap_err()).as_str());
    return Value::Object(rstd::move(output));
}

TEST(UrlBaseline, ExportPublicApiObservations) {
    auto input_path = rstd::env::var("LIHTTPTO_URL_INPUT"_str);
    if (input_path.is_err()) GTEST_SKIP();
    auto output_path = rstd::env::var("LIHTTPTO_URL_OUTPUT"_str).unwrap();
    auto input = rstd::fs::read_to_string(PathBuf::from(input_path->as_str()).as_path()).unwrap();
    auto value = rstd::json::from_str(input.as_str()).unwrap();
    Vec<Value> observations;
    for (const auto& item : value.as_array()->get()) observations.push(observe_url(item));
    auto encoded = rstd::json::to_string(Value::Array(rstd::move(observations)));
    auto file    = rstd::fs::File::create(PathBuf::from(output_path.as_str()).as_path()).unwrap();
    ASSERT_TRUE(file.write_all(encoded.as_str().as_bytes()).is_ok());
    ASSERT_TRUE(file.flush().is_ok());
}

TEST(HttpUrl, ScopedStorageFollowsRelativeResolutionAndCloning) {
    using rstd::alloc::ArcAllocator;
    using rstd::alloc::SharedAllocator;
    using rstd::alloc::SharedTrackingAllocator;
    using rstd::alloc::VirtualMemoryAllocator;
    auto tracker = SharedTrackingAllocator<VirtualMemoryAllocator>::make(VirtualMemoryAllocator {});
    Option<Url> escaped;
    {
        auto allocator   = rstd::sync::Arc<empty>::make_in(SharedAllocator::make(tracker.clone()))
                               .allocator_owner();
        auto owner_bytes = tracker.snapshot().live_bytes;
        auto url =
            Url::parse_http_in("https://example.test/long-path-segment-1/long-path-segment-2"_str,
                               allocator)
                .unwrap();
        EXPECT_TRUE(tracker.snapshot().live_bytes > owner_bytes);
        auto relative = url.resolve("../other-long-path-segment"_str).unwrap();
        EXPECT_EQ(relative.as_ref(), "https://example.test/other-long-path-segment"_str);
        auto before_clone = tracker.snapshot().live_bytes;
        escaped           = Some(relative.clone());
        EXPECT_TRUE(tracker.snapshot().live_bytes > before_clone);
    }
    EXPECT_EQ(escaped->path(), "/other-long-path-segment"_str);
    escaped = None();
    EXPECT_EQ(tracker.snapshot().live_bytes, u64());
}

TEST(Url, UpgradeToHttps) {
    auto url = Url::parse("http://example.org:80/a%2Fb?q#f"_str).unwrap();
    url.upgrade_to_https();
    EXPECT_EQ(url.as_ref(), "https://example.org/a%2Fb?q#f"_str);
    EXPECT_EQ(url.effective_port().unwrap(), u16(443));
    auto custom = Url::parse("http://example.org:8080/x"_str).unwrap();
    custom.upgrade_to_https();
    EXPECT_EQ(custom.as_ref(), "https://example.org:8080/x"_str);
    auto secure = Url::parse("http://example.org:443/"_str).unwrap();
    secure.upgrade_to_https();
    EXPECT_EQ(secure.as_ref(), "https://example.org/"_str);
}
