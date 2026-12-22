module;
#include <rstd/macro.hpp>
module lihttpto;
import :url;
import :request_target;

namespace lihttpto
{

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::string::String;

auto url_parts(ref<str> input) -> Vec<ref<str>> {
    Vec<ref<str>> result;
    while (true) {
        auto parts = input.split_once("."_str);
        if (parts.is_none()) {
            result.push(ref<str>(input));
            return result;
        }
        result.push(ref<str>(parts->get<0>()));
        input = parts->get<1>();
    }
}

auto url_forbidden_host_byte(u8 byte) -> bool {
    for (auto c : " #/:<>?@[\\]^|"_str.as_bytes())
        if (byte == c) return true;
    return false;
}

auto url_default_port(ref<str> scheme) -> Option<u16> {
    if (scheme == "http"_str || scheme == "ws"_str) return Some(u16(80));
    if (scheme == "https"_str || scheme == "wss"_str) return Some(u16(443));
    if (scheme == "ftp"_str) return Some(u16(21));
    return None();
}

enum class UrlEncode
{
    C0,
    Fragment,
    Query,
    SpecialQuery,
    Path,
    Userinfo
};

auto url_hex(u8 byte) -> int {
    auto c = byte.to_primitive();
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

auto Url::Host::clone_in(const Allocator& allocator) const -> Host {
    Host result;
    result.kind = kind;
    result.text = Text::make_in(text.as_str(), allocator.clone());
    result.ipv4 = ipv4;
    result.ipv6 = ipv6;
    return result;
}

auto Url::Host::serialize() const -> String {
    if (kind == Kind::Domain || kind == Kind::Opaque) return String::make(text.as_str());
    if (kind == Kind::Ipv4) {
        auto value = ipv4.to_primitive();
        return rstd::format("{}.{}.{}.{}",
                            u32(value >> 24),
                            u32((value >> 16) & 255),
                            u32((value >> 8) & 255),
                            u32(value & 255));
    }
    unsigned start = 8, length = 1;
    for (unsigned i = 0; i < 8;) {
        if (ipv6[usize(i)] != u16()) {
            ++i;
            continue;
        }
        auto begin = i;
        while (i < 8 && ipv6[usize(i)] == u16()) ++i;
        if (i - begin > length) {
            start  = begin;
            length = i - begin;
        }
    }
    auto result = String::make("["_str);
    for (unsigned i = 0; i < 8;) {
        if (i == start) {
            result.push_str("::"_str);
            i += length;
            continue;
        }
        if (i != 0 && i != start + length) result.push_ascii(u8(':'));
        result.push_str(rstd::format("{:x}", ipv6[usize(i)]).as_str());
        ++i;
    }
    result.push_ascii(u8(']'));
    return result;
}

Url::Record::Record(const Allocator& allocator)
    : scheme(Text::make_in(allocator.clone())),
      username(Text::make_in(allocator.clone())),
      password(Text::make_in(allocator.clone())),
      segments(Vec<Text, Allocator>::make_in(allocator.clone())),
      opaque_path(Text::make_in(allocator.clone())) {
}

auto Url::Record::clone_in(const Allocator& allocator) const -> Record {
    Record result(allocator);
    result.scheme.push_str(scheme.as_str());
    result.username.push_str(username.as_str());
    result.password.push_str(password.as_str());
    if (host) result.host = Some(host->clone_in(allocator));
    result.port = port;
    result.segments.reserve(segments.len());
    for (const auto& segment : segments)
        result.segments.push(Text::make_in(segment.as_str(), allocator.clone()));
    result.opaque = opaque;
    result.opaque_path.push_str(opaque_path.as_str());
    if (query) result.query = Some(Text::make_in(query->as_str(), allocator.clone()));
    if (fragment) result.fragment = Some(Text::make_in(fragment->as_str(), allocator.clone()));
    return result;
}

class UrlParser {
    String         input_;
    Vec<usize>     offsets_;
    usize          end_ {};
    Url::Allocator allocator_;
    Url::Record    record_;

    auto encode(ref<str> input, UrlEncode set) const -> Url::Text {
        auto           result = Url::Text::make_in(allocator_.clone());
        constexpr auto hex    = "0123456789ABCDEF"_str;
        for (auto byte : input.as_bytes()) {
            auto c      = byte.to_primitive();
            bool encode = c < 0x20 || c > 0x7e;
            if (set != UrlEncode::C0) encode |= c == ' ' || c == '"' || c == '<' || c == '>';
            if (set == UrlEncode::Fragment) encode |= c == '`';
            if (set >= UrlEncode::Query) encode |= c == '#';
            if (set == UrlEncode::SpecialQuery) encode |= c == '\'';
            if (set >= UrlEncode::Path)
                encode |= c == '?' || c == '^' || c == '`' || c == '{' || c == '}';
            if (set == UrlEncode::Userinfo)
                encode |= c == '/' || c == ':' || c == ';' || c == '=' || c == '@' || c == '[' ||
                          c == '\\' || c == ']' || c == '|';
            if (encode) {
                result.push(U'%');
                result.push(char32_t(hex[usize(c >> 4)].to_primitive()));
                result.push(char32_t(hex[usize(c & 15)].to_primitive()));
            } else {
                result.push(char32_t(c));
            }
        }
        return result;
    }

    auto at(usize i) const -> u8 { return input_.as_str()[i]; }
    auto size() const -> usize { return input_.size(); }
    auto slice(usize begin, usize end) const -> ref<str> {
        return *input_.as_str().get(begin, end);
    }
    auto file() const -> bool { return record_.scheme == "file"_str; }
    auto special() const -> bool {
        return file() || url_default_port(record_.scheme.as_str()).is_some();
    }
    auto slash(usize i) const -> bool {
        return i < size() && (at(i) == u8('/') || (special() && at(i) == u8('\\')));
    }
    auto error(UrlErrorKind kind, usize offset) const -> UrlError {
        return UrlError(rstd::move(kind), offset < offsets_.len() ? offsets_[offset] : end_);
    }

    auto ipv6(ref<str> text, usize offset) -> Result<Url::Host, UrlError> {
        auto invalid = [&] {
            return error(UrlErrorKind::InvalidIpAddress(), offset);
        };
        Url::Host host;
        host.kind      = Url::Host::Kind::Ipv6;
        unsigned count = 0, compress = 8;
        usize    pos {};
        if (text.starts_with(":"_str)) {
            if (! text.starts_with("::"_str)) return Err(invalid());
            compress = 0;
            pos      = usize(2);
        }
        while (pos < text.size()) {
            if (count == 8) return Err(invalid());
            auto begin = pos;
            while (pos < text.size() && text[pos] != u8(':')) ++pos;
            auto part = *text.get(begin, pos);
            if (part.is_empty()) return Err(invalid());
            if (part.contains("."_str)) {
                if (pos != text.size() || count > 6) return Err(invalid());
                array<unsigned, 4> octets {};
                unsigned           n = 0;
                for (auto item : url_parts(part)) {
                    if (n == 4 || item.is_empty() || item.size() > usize(3) ||
                        (item.size() > usize(1) && item[usize()] == u8('0')))
                        return Err(invalid());
                    unsigned value = 0;
                    for (auto c : item.as_bytes()) {
                        if (! rstd::ascii::is_digit(c)) return Err(invalid());
                        value = value * 10 + c.to_primitive() - '0';
                    }
                    if (value > 255) return Err(invalid());
                    octets[usize(n++)] = value;
                }
                if (n != 4) return Err(invalid());
                host.ipv6[usize(count++)] = u16((octets[usize(0)] << 8) | octets[usize(1)]);
                host.ipv6[usize(count++)] = u16((octets[usize(2)] << 8) | octets[usize(3)]);
                break;
            }
            if (part.size() > usize(4)) return Err(invalid());
            unsigned value = 0;
            for (auto c : part.as_bytes()) {
                auto digit = url_hex(c);
                if (digit < 0) return Err(invalid());
                value = value * 16 + static_cast<unsigned>(digit);
            }
            host.ipv6[usize(count++)] = u16(value);
            if (pos == text.size()) break;
            ++pos;
            if (pos < text.size() && text[pos] == u8(':')) {
                if (compress != 8) return Err(invalid());
                compress = count;
                ++pos;
            } else if (pos == text.size())
                return Err(invalid());
        }
        if (compress != 8) {
            if (count == 8) return Err(invalid());
            auto gap = 8 - count;
            for (unsigned i = count; i > compress; --i) {
                host.ipv6[usize(i - 1 + gap)] = host.ipv6[usize(i - 1)];
                host.ipv6[usize(i - 1)]       = u16();
            }
        } else if (count != 8)
            return Err(invalid());
        return Ok(rstd::move(host));
    }

    static auto number(ref<str> text) -> Option<u64> {
        unsigned radix = 10;
        usize    pos {};
        if (text.is_empty()) return None();
        if (text.starts_with("0x"_str) || text.starts_with("0X"_str)) {
            radix = 16;
            pos   = usize(2);
        } else if (text.size() >= usize(2) && text[usize()] == u8('0')) {
            radix = 8;
            pos   = usize(1);
        }
        u64 value {};
        for (; pos < text.size(); ++pos) {
            auto digit = url_hex(text[pos]);
            if (digit < 0 || static_cast<unsigned>(digit) >= radix) return None();
            // Saturate without losing syntactic recognition of an IPv4 number.
            if (value <= u64(0xffffffff)) value = value * u64(radix) + u64(digit);
        }
        return Some(value);
    }

    auto host(ref<str> text, usize offset) -> Result<Url::Host, UrlError> {
        if (text.starts_with("["_str)) {
            if (! text.ends_with("]"_str))
                return Err(error(UrlErrorKind::InvalidIpAddress(), offset));
            return ipv6(*text.get(usize(1), text.size() - usize(1)), offset);
        }
        Url::Host result;
        if (! special()) {
            for (auto c : text.as_bytes()) {
                if (c == u8() || c == u8('\t') || c == u8('\n') || c == u8('\r') ||
                    url_forbidden_host_byte(c))
                    return Err(error(UrlErrorKind::InvalidCharacter(), offset));
            }
            result.kind = Url::Host::Kind::Opaque;
            result.text = encode(text, UrlEncode::C0);
            return Ok(rstd::move(result));
        }
        if (text.is_empty()) return Err(error(UrlErrorKind::MissingHost(), offset));
        auto decoded = Url::Text::make_in(allocator_.clone());
        for (usize i {}; i < text.size(); ++i) {
            auto c = text[i];
            if (c == u8('%') && i + usize(2) < text.size()) {
                auto a = url_hex(text[i + usize(1)]), b = url_hex(text[i + usize(2)]);
                if (a >= 0 && b >= 0) {
                    c = u8(a * 16 + b);
                    i += usize(2);
                }
            }
            if (c <= u8(32) || c == u8(127) || c == u8('%') || url_forbidden_host_byte(c))
                return Err(error(UrlErrorKind::InvalidCharacter(), offset + i));
            if (c >= u8(128)) return Err(error(UrlErrorKind::UnsupportedHost(), offset + i));
            decoded.push(char32_t(c.to_primitive()));
        }
        result.text = rstd::move(decoded);
        result.text.as_mut_str().make_ascii_lowercase();
        auto parts = url_parts(result.text.as_str());
        for (auto part : parts) {
            if (part.starts_with("xn--"_str))
                return Err(error(UrlErrorKind::UnsupportedHost(), offset));
        }
        if (parts.len() > usize(1) && parts[parts.len() - usize(1)].is_empty()) parts.pop();
        auto last   = parts[parts.len() - usize(1)];
        bool digits = ! last.is_empty();
        for (auto c : last.as_bytes()) digits &= rstd::ascii::is_digit(c);
        if (! digits && number(last).is_none()) return Ok(rstd::move(result));
        auto invalid = [&] {
            return error(UrlErrorKind::InvalidIpAddress(), offset);
        };
        if (parts.len() > usize(4)) return Err(invalid());
        u64 value {};
        for (usize i {}; i < parts.len(); ++i) {
            auto parsed = number(parts[i]);
            if (parsed.is_none()) return Err(invalid());
            if (i + usize(1) < parts.len()) {
                if (*parsed > u64(255)) return Err(invalid());
                value += *parsed << u64(8 * (3 - i.to_primitive()));
            } else {
                auto limit = u64(1) << u64(8 * (5 - parts.len().to_primitive()));
                if (*parsed >= limit) return Err(invalid());
                value += *parsed;
            }
        }
        result.kind = Url::Host::Kind::Ipv4;
        result.ipv4 = u32(value.to_primitive());
        result.text.clear();
        return Ok(rstd::move(result));
    }

    auto authority(usize& pos) -> Result<empty, UrlError> {
        auto begin = pos;
        while (pos < size() && ! slash(pos) && at(pos) != u8('?') && at(pos) != u8('#')) ++pos;
        auto end         = pos;
        auto host_begin  = begin;
        bool credentials = false;
        for (auto i = begin; i < end; ++i) {
            if (at(i) == u8('@')) {
                credentials = true;
                host_begin  = i + usize(1);
            }
        }
        record_.username.clear();
        record_.password.clear();
        record_.port = None();
        if (credentials) {
            auto info  = slice(begin, host_begin - usize(1));
            auto parts = info.split_once(":"_str);
            record_.username =
                encode(parts.is_some() ? parts->get<0>() : info, UrlEncode::Userinfo);
            if (parts.is_some()) record_.password = encode(parts->get<1>(), UrlEncode::Userinfo);
        }
        auto host_end = host_begin;
        if (host_begin < end && at(host_begin) == u8('[')) {
            while (host_end < end && at(host_end) != u8(']')) ++host_end;
            if (host_end == end) return Err(error(UrlErrorKind::InvalidIpAddress(), host_begin));
            ++host_end;
            if (host_end < end && at(host_end) != u8(':'))
                return Err(error(UrlErrorKind::InvalidPort(), host_end));
        } else {
            while (host_end < end && at(host_end) != u8(':')) ++host_end;
        }
        if (host_begin == host_end && (credentials || host_end < end))
            return Err(error(UrlErrorKind::MissingHost(), host_begin));
        record_.host = Some(rstd_try(host(slice(host_begin, host_end), host_begin)));
        if (host_end < end) {
            u32 value {};
            for (auto i = host_end + usize(1); i < end; ++i) {
                if (! rstd::ascii::is_digit(at(i)))
                    return Err(error(UrlErrorKind::InvalidPort(), i));
                value = value * u32(10) + u32(at(i).to_primitive() - '0');
                if (value > u32(65535)) return Err(error(UrlErrorKind::InvalidPort(), i));
            }
            auto port = u16(value.to_primitive());
            if (host_end + usize(1) != end &&
                url_default_port(record_.scheme.as_str()) != Some(port))
                record_.port = Some(port);
        }
        return Ok(empty {});
    }

    void tail(usize pos) {
        if (pos < size() && at(pos) == u8('?')) {
            auto begin = ++pos;
            while (pos < size() && at(pos) != u8('#')) ++pos;
            record_.query = Some(
                encode(slice(begin, pos), special() ? UrlEncode::SpecialQuery : UrlEncode::Query));
        }
        if (pos < size() && at(pos) == u8('#'))
            record_.fragment = Some(encode(slice(pos + usize(1), size()), UrlEncode::Fragment));
    }

    static auto drive_letter(ref<str> text) -> bool {
        return text.size() == usize(2) && rstd::ascii::is_alpha(text[usize()]) &&
               (text[usize(1)] == u8(':') || text[usize(1)] == u8('|'));
    }
    auto starts_drive(usize pos) const -> bool {
        if (pos + usize(2) > size() || ! rstd::ascii::is_alpha(at(pos)) ||
            (at(pos + usize(1)) != u8(':') && at(pos + usize(1)) != u8('|')))
            return false;
        return pos + usize(2) == size() || slash(pos + usize(2)) || at(pos + usize(2)) == u8('?') ||
               at(pos + usize(2)) == u8('#');
    }
    void shorten() {
        if (file() && record_.segments.len() == usize(1) &&
            drive_letter(record_.segments[usize()].as_str()))
            return;
        record_.segments.pop();
    }
    void path(usize pos, bool consume_slash = true) {
        if (pos == size() || at(pos) == u8('?') || at(pos) == u8('#')) {
            if (special() && (record_.segments.is_empty() || ! consume_slash))
                record_.segments.push(Url::Text::make_in(allocator_.clone()));
            tail(pos);
            return;
        }
        if (consume_slash && slash(pos)) ++pos;
        while (true) {
            auto begin = pos;
            while (pos < size() && ! slash(pos) && at(pos) != u8('?') && at(pos) != u8('#')) ++pos;
            auto segment = encode(slice(begin, pos), UrlEncode::Path);
            auto lower   = segment.clone();
            lower.as_mut_str().make_ascii_lowercase();
            bool one = lower == "."_str || lower == "%2e"_str;
            bool two = lower == ".."_str || lower == ".%2e"_str || lower == "%2e."_str ||
                       lower == "%2e%2e"_str;
            if (two) shorten();
            if (! one && ! two) {
                if (file() && record_.segments.is_empty() && drive_letter(segment.as_str())) {
                    segment.truncate(usize(1));
                    segment.push(U':');
                }
                record_.segments.push(rstd::move(segment));
            } else if (! slash(pos))
                record_.segments.push(Url::Text::make_in(allocator_.clone()));
            if (! slash(pos)) break;
            ++pos;
        }
        tail(pos);
    }

    auto file_url(usize pos, Option<ref<Url::Record>> base) -> Result<empty, UrlError> {
        record_.scheme.clear();
        record_.scheme.push_str("file"_str);
        record_.host = Some(Url::Host {});
        if (base && (*base)->scheme != "file"_str) base = None();
        if (slash(pos)) {
            ++pos;
            if (slash(pos)) {
                auto begin = ++pos;
                while (pos < size() && ! slash(pos) && at(pos) != u8('?') && at(pos) != u8('#'))
                    ++pos;
                auto text = slice(begin, pos);
                if (drive_letter(text)) {
                    path(begin, false);
                    return Ok(empty {});
                }
                if (! text.is_empty()) {
                    auto parsed = rstd_try(host(text, begin));
                    if (parsed.kind == Url::Host::Kind::Domain && parsed.text == "localhost"_str)
                        parsed.text.clear();
                    record_.host = Some(rstd::move(parsed));
                }
                path(pos);
            } else {
                if (base) {
                    record_.host = Some((*base)->host->clone_in(allocator_));
                    if (! starts_drive(pos) && ! (*base)->segments.is_empty() &&
                        drive_letter((*base)->segments[usize()].as_str()))
                        record_.segments.push(Url::Text::make_in(
                            (*base)->segments[usize()].as_str(), allocator_.clone()));
                }
                path(pos, false);
            }
        } else if (base) {
            record_          = (*base)->clone_in(allocator_);
            record_.fragment = None();
            if (pos == size() || at(pos) == u8('?') || at(pos) == u8('#'))
                tail(pos);
            else {
                record_.query = None();
                if (starts_drive(pos))
                    record_.segments.clear();
                else
                    shorten();
                path(pos, false);
            }
        } else
            path(pos, false);
        return Ok(empty {});
    }

    auto relative(usize pos, const Url::Record& base) -> Result<empty, UrlError> {
        record_          = base.clone_in(allocator_);
        record_.fragment = None();
        if (base.opaque) {
            if (pos == size() || at(pos) != u8('#'))
                return Err(error(UrlErrorKind::InvalidSyntax(), pos));
            tail(pos);
            return Ok(empty {});
        }
        if (slash(pos)) {
            record_.query = None();
            record_.segments.clear();
            if (slash(pos + usize(1))) {
                pos += usize(2);
                if (special())
                    while (slash(pos)) ++pos;
                rstd_try(authority(pos));
            }
            path(pos);
        } else if (pos == size() || at(pos) == u8('?') || at(pos) == u8('#')) {
            tail(pos);
        } else {
            record_.query = None();
            record_.segments.pop();
            path(pos);
        }
        return Ok(empty {});
    }

public:
    explicit UrlParser(ref<str> input, const Url::Allocator& allocator = {})
        : allocator_(allocator.clone()), record_(allocator_) {
        usize begin {}, end = input.size();
        while (begin < end && input[begin] <= u8(32)) ++begin;
        while (end > begin && input[end - usize(1)] <= u8(32)) --end;
        end_       = end;
        auto chunk = begin;
        for (auto i = begin; i < end; ++i) {
            auto c = input[i];
            if (c == u8('\t') || c == u8('\r') || c == u8('\n')) {
                input_.push_str(*input.get(chunk, i));
                chunk = i + usize(1);
            } else
                offsets_.push(usize(i));
        }
        input_.push_str(*input.get(chunk, end));
    }

    auto parse(Option<ref<Url::Record>> base) -> Result<Url, UrlError> {
        usize pos {};
        if (size() > usize() && rstd::ascii::is_alpha(at(pos))) {
            ++pos;
            while (pos < size() && (rstd::ascii::is_alnum(at(pos)) || at(pos) == u8('+') ||
                                    at(pos) == u8('-') || at(pos) == u8('.')))
                ++pos;
        }
        if (pos == usize() || pos == size() || at(pos) != u8(':')) {
            if (! base || (*base)->scheme.is_empty())
                return Err(error(UrlErrorKind::MissingScheme(), usize()));
            if ((*base)->scheme == "file"_str)
                rstd_try(file_url(usize(), base));
            else
                rstd_try(relative(usize(), **base));
            return Ok(Url(rstd::move(record_), allocator_));
        }
        record_.scheme.push_str(slice(usize(), pos));
        record_.scheme.as_mut_str().make_ascii_lowercase();
        ++pos;
        if (file()) {
            rstd_try(file_url(pos, base));
        } else if (special()) {
            if (base && (*base)->scheme == record_.scheme &&
                ! (pos + usize(1) < size() && at(pos) == u8('/') &&
                   at(pos + usize(1)) == u8('/'))) {
                rstd_try(relative(pos, **base));
            } else {
                while (slash(pos)) ++pos;
                rstd_try(authority(pos));
                path(pos);
            }
        } else if (slash(pos)) {
            if (slash(pos + usize(1))) {
                pos += usize(2);
                rstd_try(authority(pos));
            }
            path(pos);
        } else {
            record_.opaque = true;
            auto begin     = pos;
            while (pos < size() && at(pos) != u8('?') && at(pos) != u8('#')) ++pos;
            record_.opaque_path = encode(slice(begin, pos), UrlEncode::C0);
            if (pos < size() && record_.opaque_path.as_str().ends_with(" "_str)) {
                record_.opaque_path.truncate(record_.opaque_path.len() - usize(1));
                record_.opaque_path.push_str("%20"_str);
            }
            tail(pos);
        }
        return Ok(Url(rstd::move(record_), allocator_));
    }
};

Url::Url(Record record, const Allocator& allocator)
    : record_(rstd::move(record)), source_(Text::make_in(allocator.clone())) {
    serialize();
}

void Url::serialize() {
    auto append = [&](Component& part, ref<str> value) {
        part = { .offset = source_.len(), .size = value.size(), .present = true };
        source_.push_str(value);
    };
    append(scheme_, record_.scheme.as_str());
    source_.push(U':');
    if (record_.host.is_some()) {
        source_.push_str("//"_str);
        authority_ = { .offset = source_.len(), .present = true };
        if (! record_.username.is_empty() || ! record_.password.is_empty()) {
            auto info = record_.username.clone();
            if (! record_.password.is_empty()) {
                info.push(U':');
                info.push_str(record_.password.as_str());
            }
            append(userinfo_, info.as_str());
            source_.push(U'@');
        }
        append(host_, record_.host->serialize().as_str());
        if (record_.port.is_some()) {
            source_.push(U':');
            append(port_, rstd::format("{}", *record_.port).as_str());
        }
        authority_.size = source_.len() - authority_.offset;
    } else if (! record_.opaque && record_.segments.len() > usize(1) &&
               record_.segments[usize()].is_empty()) {
        source_.push_str("/."_str);
    }
    path_ = { .offset = source_.len(), .present = true };
    if (record_.opaque)
        source_.push_str(record_.opaque_path.as_str());
    else
        for (const auto& segment : record_.segments) {
            source_.push(U'/');
            source_.push_str(segment.as_str());
        }
    path_.size = source_.len() - path_.offset;
    if (record_.query.is_some()) {
        source_.push(U'?');
        append(query_, record_.query->as_str());
    }
    if (record_.fragment.is_some()) {
        source_.push(U'#');
        append(fragment_, record_.fragment->as_str());
    }
}

auto Url::parse(ref<str> input) -> Result<Url, UrlError> {
    return UrlParser(input).parse(None());
}
auto Url::parse(ref<str> input, const Url& base) -> Result<Url, UrlError> {
    return UrlParser(input, base.source_.allocator())
        .parse(Some(ref<Url::Record>::from_ref(base.record_)));
}
auto Url::resolve(ref<str> input) const -> Result<Url, UrlError> {
    return parse(input, *this);
}
auto Url::to_file_path() const -> Result<rstd::path::PathBuf, UrlError> {
    using rstd::path::PathBuf;
    if (record_.scheme != "file"_str)
        return Err(UrlError(UrlErrorKind::UnsupportedScheme(), usize()));
    const auto host = record_.host.is_some() ? record_.host->serialize() : String();
#if RSTD_OS_WINDOWS
    if ((! host.is_empty() && record_.host->kind == Host::Kind::Ipv6) || host == "."_str)
        return Err(UrlError(UrlErrorKind::UnsupportedHost(), host_.offset));
#else
    if (! host.is_empty()) return Err(UrlError(UrlErrorKind::UnsupportedHost(), host_.offset));
#endif
    Vec<u8> bytes = Vec<u8>::with_capacity(path_.size + host.len() + usize(2));
#if RSTD_OS_WINDOWS
    if (! host.is_empty()) {
        bytes.push(u8('\\'));
        bytes.push(u8('\\'));
        bytes.extend_from_slice(host.as_str().as_bytes());
    }
#endif
    usize offset = path_.offset;
    for (usize segment_index; segment_index < record_.segments.len(); ++segment_index) {
        const auto segment = record_.segments[segment_index].as_str();
        ++offset;
#if RSTD_OS_WINDOWS
        if (segment_index != usize() || ! host.is_empty()) bytes.push(u8('\\'));
        const auto begin = bytes.len();
#else
        bytes.push(u8('/'));
#endif
        for (usize i; i < segment.len(); ++i) {
            auto byte = segment[i];
            if (byte == u8('%') && i + usize(2) < segment.len()) {
                const auto high = url_hex(segment[i + usize(1)]);
                const auto low  = url_hex(segment[i + usize(2)]);
                if (high >= 0 && low >= 0) {
                    byte = u8(static_cast<unsigned>(high * 16 + low));
                    if (byte == u8())
                        return Err(UrlError(UrlErrorKind::InvalidCharacter(), offset + i));
                    i += usize(2);
                }
            }
            if (byte == u8()) return Err(UrlError(UrlErrorKind::InvalidCharacter(), offset + i));
            bytes.push(u8(byte));
        }
#if RSTD_OS_WINDOWS
        if (segment_index == usize()) {
            if (host.is_empty()) {
                if (bytes.len() - begin != usize(2) || ! rstd::ascii::is_alpha(bytes[begin]) ||
                    bytes[begin + usize(1)] != u8(':'))
                    return Err(UrlError(UrlErrorKind::InvalidSyntax(), offset));
                if (record_.segments.len() == usize(1)) bytes.push(u8('\\'));
            } else if (bytes.len() == begin)
                return Err(UrlError(UrlErrorKind::InvalidSyntax(), offset));
        }
#endif
        offset += segment.len();
    }
#if RSTD_OS_WINDOWS
    auto decoded = String::from_utf8(rstd::move(bytes));
    if (decoded.is_err()) return Err(UrlError(UrlErrorKind::InvalidCharacter(), path_.offset));
    auto result = PathBuf::from(rstd::move(*decoded));
    if (! result.as_path().is_absolute())
        return Err(UrlError(UrlErrorKind::InvalidSyntax(), path_.offset));
    return Ok(rstd::move(result));
#else
    if (bytes.is_empty()) bytes.push(u8('/'));
    return Ok(PathBuf::from(rstd::os::unix::ffi::OsStringExt::from_vec(rstd::move(bytes))));
#endif
}
auto Url::parse_http(ref<str> input) -> Result<Url, UrlError> {
    return parse_http_in(input, {});
}

auto Url::parse_http_in(ref<str> input, const Allocator& allocator) -> Result<Url, UrlError> {
    auto url = rstd_try(UrlParser(input, allocator).parse(None()));
    if (url.record_.scheme != "http"_str && url.record_.scheme != "https"_str)
        return Err(UrlError(UrlErrorKind::UnsupportedScheme(), usize()));
    return Ok(rstd::move(url));
}

auto Url::as_ref() const noexcept -> ref<str> {
    return source_.as_str();
}
auto Url::component(Component value) const noexcept -> Option<ref<str>> {
    if (! value.present) return None();
    return source_.as_str().get(value.offset, value.offset + value.size);
}
auto Url::scheme() const noexcept -> Option<ref<str>> {
    return component(scheme_);
}
auto Url::authority() const noexcept -> Option<ref<str>> {
    return component(authority_);
}
auto Url::userinfo() const noexcept -> Option<ref<str>> {
    return component(userinfo_);
}
auto Url::username() const noexcept -> ref<str> {
    return record_.username.as_str();
}
auto Url::password() const noexcept -> ref<str> {
    return record_.password.as_str();
}
auto Url::host() const noexcept -> Option<ref<str>> {
    return component(host_);
}
auto Url::port() const noexcept -> Option<ref<str>> {
    return component(port_);
}
auto Url::effective_port() const -> Option<u16> {
    return record_.port.is_some() ? record_.port : url_default_port(record_.scheme.as_str());
}
auto Url::path() const noexcept -> ref<str> {
    return *component(path_);
}
auto Url::query() const noexcept -> Option<ref<str>> {
    return component(query_);
}
auto Url::fragment() const noexcept -> Option<ref<str>> {
    return component(fragment_);
}
auto Url::request_target() const -> String {
    String target;
    // The URL serializer allows characters outside the HTTP request-target grammar.
    auto append = [&](ref<str> component, bool query) {
        constexpr auto hex = "0123456789ABCDEF"_str;
        for (auto byte : component.as_bytes()) {
            if (byte == u8('%') || byte == u8('/') || (query && byte == u8('?')) ||
                path_byte(byte)) {
                target.push_ascii(byte);
            } else {
                auto c = byte.to_primitive();
                target.push_ascii(u8('%'));
                target.push_ascii(hex[usize(c >> 4)]);
                target.push_ascii(hex[usize(c & 15)]);
            }
        }
    };
    append(path().is_empty() && record_.host.is_some() ? "/"_str : path(), false);
    if (record_.query.is_some()) {
        target.push_ascii(u8('?'));
        append(record_.query->as_str(), true);
    }
    return target;
}
auto Url::clone() const -> Url {
    return clone_in(source_.allocator());
}
auto Url::clone_in(const Allocator& allocator) const -> Url {
    if (record_.scheme.is_empty()) return Url();
    return Url(record_.clone_in(allocator), allocator);
}
auto HttpOrigin::authority() const -> String {
    if (url_default_port(scheme.as_str()) == Some(port)) return host.clone();
    return rstd::format("{}:{}", host, port);
}
auto HttpOrigin::serialize() const -> String {
    return rstd::format("{}://{}", scheme, authority());
}
auto Url::host_name() const noexcept -> Option<ref<str>> {
    auto value = host();
    if (value.is_none()) return None();
    if (record_.host->kind == Host::Kind::Ipv6)
        return value->get(usize(1), value->len() - usize(1));
    return value;
}
auto Url::http_origin() const -> Option<HttpOrigin> {
    if (record_.host.is_none() || (record_.scheme != "http"_str && record_.scheme != "https"_str))
        return None();
    return Some(HttpOrigin {
        String::make(record_.scheme.as_str()), record_.host->serialize(), *effective_port() });
}
auto Url::same_http_origin(const Url& other) const -> bool {
    auto left = http_origin(), right = other.http_origin();
    return left.is_some() && right.is_some() && left->scheme == right->scheme &&
           left->host == right->host && left->port == right->port;
}

UrlOrigin::UrlOrigin(): identity_(Some(Arc<OpaqueIdentity>::make())) {
}
UrlOrigin::UrlOrigin(Tuple tuple): tuple_(Some(rstd::move(tuple))) {
}
UrlOrigin::UrlOrigin(Arc<OpaqueIdentity> identity): identity_(Some(rstd::move(identity))) {
}
auto UrlOrigin::is_opaque() const -> bool {
    return tuple_.is_none();
}
auto UrlOrigin::tuple() const -> Option<ref<Tuple>> {
    if (tuple_.is_none()) return None();
    return Some(ref<Tuple>::from_ref(*tuple_));
}
auto UrlOrigin::serialize() const -> String {
    if (is_opaque()) return String::make("null"_str);
    auto value = rstd::format("{}://{}", tuple_->scheme, tuple_->host);
    if (tuple_->port.is_some()) value.push_str(rstd::format(":{}", *tuple_->port).as_str());
    return value;
}
auto UrlOrigin::same_origin(const UrlOrigin& other) const -> bool {
    if (is_opaque() != other.is_opaque()) return false;
    if (is_opaque()) return Arc<OpaqueIdentity>::ptr_eq(*identity_, *other.identity_);
    return tuple_->scheme == other.tuple_->scheme && tuple_->host == other.tuple_->host &&
           tuple_->port == other.tuple_->port;
}
auto UrlOrigin::clone() const -> UrlOrigin {
    if (is_opaque()) return UrlOrigin(identity_->clone());
    return UrlOrigin(Tuple { tuple_->scheme.clone(), tuple_->host.clone(), tuple_->port });
}
auto Url::origin() const -> Result<UrlOrigin, UrlError> {
    if (record_.host.is_some() && url_default_port(record_.scheme.as_str()).is_some())
        return Ok(UrlOrigin(UrlOrigin::Tuple {
            String::make(record_.scheme.as_str()), record_.host->serialize(), record_.port }));
    if (record_.scheme == "blob"_str) {
        auto embedded = Url::parse(path());
        if (embedded.is_err() && embedded.unwrap_err().kind().is_UnsupportedHost())
            return Err(rstd::move(embedded).unwrap_err());
        if (embedded.is_ok() &&
            (embedded->record_.scheme == "http"_str || embedded->record_.scheme == "https"_str))
            return embedded->origin();
    }
    return Ok(UrlOrigin());
}

} // namespace lihttpto

namespace lihttpto
{
void Url::upgrade_to_https() {
    if (scheme() != Some("http"_str)) return;
    record_.scheme.push(U's');
    if (record_.port == url_default_port(record_.scheme.as_str())) record_.port = None();
    *this = Url(rstd::move(record_), source_.allocator());
}

auto Url::numeric_address() const -> Option<rstd::net::SocketAddr> {
    using namespace rstd::net;
    auto port = effective_port();
    if (record_.host.is_none() || port.is_none()) return None();
    const auto& host = *record_.host;
    if (host.kind == Host::Kind::Ipv4) {
        auto v = host.ipv4.to_primitive();
        return Some(
            SocketAddr::ipv4(Ipv4Addr::make(u8(v >> 24), u8(v >> 16), u8(v >> 8), u8(v)), *port));
    }
    if (host.kind == Host::Kind::Ipv6)
        return Some(SocketAddr::ipv6(Ipv6Addr::make(host.ipv6[usize(0)],
                                                    host.ipv6[usize(1)],
                                                    host.ipv6[usize(2)],
                                                    host.ipv6[usize(3)],
                                                    host.ipv6[usize(4)],
                                                    host.ipv6[usize(5)],
                                                    host.ipv6[usize(6)],
                                                    host.ipv6[usize(7)]),
                                     *port));
    return None();
}
} // namespace lihttpto
