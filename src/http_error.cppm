module;
#include <rstd/enum.hpp>

export module lihttpto:http_error;
export import rstd;

namespace lihttpto
{

using namespace rstd::prelude;
using namespace rstd::literals;

export struct UrlErrorKind {
    RSTD_ENUM(UrlErrorKind,
              (InvalidSyntax),
              (InvalidCharacter),
              (InvalidPercentEncoding),
              (InvalidIpAddress),
              (InvalidPort),
              (UnexpectedEnd),
              (MissingScheme),
              (UnsupportedScheme),
              (UnsupportedHost),
              (MissingAuthority),
              (MissingHost))
};

export struct QueryErrorKind {
    RSTD_ENUM(QueryErrorKind, (InvalidPercentEncoding), (InvalidUtf8))
};

export struct CookieErrorKind {
    RSTD_ENUM(CookieErrorKind,
              (EmptyName),
              (InvalidName),
              (InvalidValue),
              (InvalidAttribute),
              (InvalidSyntax))
};

export struct HttpParseErrorKind {
    RSTD_ENUM(HttpParseErrorKind,
              (InvalidStartLine),
              (InvalidHeaderLine),
              (InvalidSyntax),
              (HeaderTooLarge),
              (UnexpectedEof))
};

export class UrlError {
public:
    constexpr UrlError(UrlErrorKind kind, usize offset) noexcept
        : kind_(rstd::move(kind)), offset_(offset) {}

    [[nodiscard]]
    constexpr auto kind() const noexcept -> const UrlErrorKind& {
        return kind_;
    }

    [[nodiscard]]
    constexpr auto offset() const noexcept -> usize {
        return offset_;
    }

private:
    UrlErrorKind kind_;
    usize        offset_;
};

export class HttpParseError {
public:
    constexpr HttpParseError(HttpParseErrorKind kind, usize offset) noexcept
        : kind_(rstd::move(kind)), offset_(offset) {}

    [[nodiscard]]
    constexpr auto kind() const noexcept -> const HttpParseErrorKind& {
        return kind_;
    }

    [[nodiscard]]
    constexpr auto offset() const noexcept -> usize {
        return offset_;
    }

private:
    HttpParseErrorKind kind_;
    usize              offset_;
};

export class QueryError {
public:
    constexpr QueryError(QueryErrorKind kind, usize offset) noexcept
        : kind_(rstd::move(kind)), offset_(offset) {}

    [[nodiscard]]
    constexpr auto kind() const noexcept -> const QueryErrorKind& {
        return kind_;
    }

    [[nodiscard]]
    constexpr auto offset() const noexcept -> usize {
        return offset_;
    }

private:
    QueryErrorKind kind_;
    usize          offset_;
};

export class CookieError {
public:
    constexpr CookieError(CookieErrorKind kind, usize offset) noexcept
        : kind_(rstd::move(kind)), offset_(offset) {}

    [[nodiscard]]
    constexpr auto kind() const noexcept -> const CookieErrorKind& {
        return kind_;
    }

    [[nodiscard]]
    constexpr auto offset() const noexcept -> usize {
        return offset_;
    }

private:
    CookieErrorKind kind_;
    usize           offset_;
};

inline auto message(const UrlErrorKind& kind) noexcept -> ref<str> {
    switch (kind.tag()) {
    case UrlErrorKind::Tag::InvalidSyntax: return "invalid URL"_str;
    case UrlErrorKind::Tag::InvalidCharacter: return "invalid character in URL"_str;
    case UrlErrorKind::Tag::InvalidPercentEncoding: return "invalid percent encoding in URL"_str;
    case UrlErrorKind::Tag::InvalidIpAddress: return "invalid IP address in URL"_str;
    case UrlErrorKind::Tag::InvalidPort: return "invalid port in URL"_str;
    case UrlErrorKind::Tag::UnexpectedEnd: return "unexpected end of URL"_str;
    case UrlErrorKind::Tag::MissingScheme: return "URL needs a scheme or a base"_str;
    case UrlErrorKind::Tag::UnsupportedScheme: return "unsupported URL scheme"_str;
    case UrlErrorKind::Tag::UnsupportedHost: return "URL host requires IDNA processing"_str;
    case UrlErrorKind::Tag::MissingAuthority: return "HTTP URL is missing an authority"_str;
    case UrlErrorKind::Tag::MissingHost: return "HTTP URL is missing a host"_str;
    }
    rstd::unreachable();
}

inline auto message(const HttpParseErrorKind& kind) noexcept -> ref<str> {
    switch (kind.tag()) {
    case HttpParseErrorKind::Tag::InvalidStartLine: return "invalid HTTP start line"_str;
    case HttpParseErrorKind::Tag::InvalidHeaderLine: return "invalid HTTP field line"_str;
    case HttpParseErrorKind::Tag::InvalidSyntax: return "invalid HTTP message syntax"_str;
    case HttpParseErrorKind::Tag::HeaderTooLarge: return "HTTP field section is too large"_str;
    case HttpParseErrorKind::Tag::UnexpectedEof: return "unexpected end of HTTP message head"_str;
    }
    rstd::unreachable();
}

inline auto message(const QueryErrorKind& kind) noexcept -> ref<str> {
    switch (kind.tag()) {
    case QueryErrorKind::Tag::InvalidPercentEncoding:
        return "invalid percent encoding in query"_str;
    case QueryErrorKind::Tag::InvalidUtf8: return "invalid UTF-8 in query"_str;
    }
    rstd::unreachable();
}

inline auto message(const CookieErrorKind& kind) noexcept -> ref<str> {
    switch (kind.tag()) {
    case CookieErrorKind::Tag::EmptyName: return "empty cookie name"_str;
    case CookieErrorKind::Tag::InvalidName: return "invalid cookie name"_str;
    case CookieErrorKind::Tag::InvalidValue: return "invalid cookie value"_str;
    case CookieErrorKind::Tag::InvalidAttribute: return "invalid cookie attribute"_str;
    case CookieErrorKind::Tag::InvalidSyntax: return "invalid cookie syntax"_str;
    }
    rstd::unreachable();
}

} // namespace lihttpto

namespace rstd
{

export template<>
struct Impl<fmt::Display, lihttpto::UrlError> : ImplBase<lihttpto::UrlError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return formatter.write_str(lihttpto::message(this->self().kind()));
    }
};

export template<>
struct Impl<fmt::Display, lihttpto::HttpParseError> : ImplBase<lihttpto::HttpParseError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return formatter.write_str(lihttpto::message(this->self().kind()));
    }
};

export template<>
struct Impl<fmt::Display, lihttpto::QueryError> : ImplBase<lihttpto::QueryError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return formatter.write_str(lihttpto::message(this->self().kind()));
    }
};

export template<>
struct Impl<fmt::Display, lihttpto::CookieError> : ImplBase<lihttpto::CookieError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return formatter.write_str(lihttpto::message(this->self().kind()));
    }
};

export template<>
struct Impl<fmt::Debug, lihttpto::UrlError> : ImplBase<lihttpto::UrlError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return as<fmt::Display>(this->self()).fmt(formatter);
    }
};

export template<>
struct Impl<fmt::Debug, lihttpto::HttpParseError> : ImplBase<lihttpto::HttpParseError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return as<fmt::Display>(this->self()).fmt(formatter);
    }
};

export template<>
struct Impl<fmt::Debug, lihttpto::QueryError> : ImplBase<lihttpto::QueryError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return as<fmt::Display>(this->self()).fmt(formatter);
    }
};

export template<>
struct Impl<fmt::Debug, lihttpto::CookieError> : ImplBase<lihttpto::CookieError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return as<fmt::Display>(this->self()).fmt(formatter);
    }
};

export template<>
struct Impl<error::Error, lihttpto::UrlError> : DefaultInImpl<error::Error, lihttpto::UrlError> {};

export template<>
struct Impl<error::Error, lihttpto::HttpParseError>
    : DefaultInImpl<error::Error, lihttpto::HttpParseError> {};

export template<>
struct Impl<error::Error, lihttpto::QueryError>
    : DefaultInImpl<error::Error, lihttpto::QueryError> {};

export template<>
struct Impl<error::Error, lihttpto::CookieError>
    : DefaultInImpl<error::Error, lihttpto::CookieError> {};

} // namespace rstd

namespace lihttpto
{

static_assert(Impled<UrlError, rstd::error::Error>);
static_assert(Impled<HttpParseError, rstd::error::Error>);
static_assert(Impled<QueryError, rstd::error::Error>);
static_assert(Impled<CookieError, rstd::error::Error>);

} // namespace lihttpto
