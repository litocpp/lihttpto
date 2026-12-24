module;
#include <rstd/enum.hpp>
#include <rstd/macro.hpp>
export module lihttpto:header;
export import :syntax;
import rstd;
using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::alloc::ArcAllocator;
using rstd::alloc::SharedAllocator;

namespace lihttpto::detail
{
using ScopedHeaderBytes = Box<u8[], ArcAllocator>;

class HeaderBytes {
    RSTD_ENUM(HeaderBytes, (Global, (Vec<u8> bytes;)), (Scoped, (ScopedHeaderBytes bytes;)))

public:
    static auto copy(slice<u8> bytes) noexcept(! rstd::panic_::can_unwind) -> HeaderBytes {
        return Global(Vec<u8>::from(bytes));
    }
    static auto copy_in(slice<u8> bytes, const ArcAllocator& allocator) -> HeaderBytes {
        if (allocator.as_ref() == ::alloc::allocator_ref(::alloc::GLOBAL)) return copy(bytes);
        auto stored = Vec<u8, ArcAllocator>::with_capacity_in(bytes.len(), allocator.clone());
        stored.extend_from_slice(bytes);
        return Scoped(stored.into_boxed_slice());
    }
    auto as_slice() const noexcept -> slice<u8> {
        return is_Global() ? as_Global().bytes.as_slice() : as_Scoped().bytes.deref();
    }
    auto clone() const -> HeaderBytes {
        return is_Global() ? Global(as_Global().bytes.clone()) : Scoped(as_Scoped().bytes.clone());
    }
};
} // namespace lihttpto::detail

export namespace lihttpto
{
class HeaderError {
    RSTD_ENUM(HeaderError, (InvalidName), (InvalidValue), (InvalidText), (Duplicate))
    usize offset_ {};

public:
    auto offset() const noexcept -> usize { return offset_; }
    auto at(usize offset) && noexcept -> HeaderError {
        offset_ = offset;
        return rstd::move(*this);
    }
};
class HeaderName : public Clone::Members<HeaderName> {
    friend struct Header;
    detail::HeaderBytes text_;
    explicit HeaderName(detail::HeaderBytes text): text_(rstd::move(text)) {}

    static auto validate(ref<str> text) noexcept(! rstd::panic_::can_unwind)
        -> Result<empty, HeaderError> {
        rstd::parse::TextCursor cursor(rstd::parse::text_input(text));
        if (rstd::parse::consume_while_one(cursor, token_byte).is_none() || ! cursor.is_eof())
            return Err(HeaderError::InvalidName().at(cursor.position()));
        return Ok(empty {});
    }

public:
    static auto make(ref<str> text) noexcept(! rstd::panic_::can_unwind)
        -> Result<HeaderName, HeaderError> {
        rstd_try(validate(text));
        return Ok(HeaderName { detail::HeaderBytes::copy(text.as_bytes()) });
    }
    static auto make(String text) noexcept(! rstd::panic_::can_unwind)
        -> Result<HeaderName, HeaderError> {
        rstd_try(validate(text.as_str()));
        return Ok(HeaderName { detail::HeaderBytes::Global(rstd::move(text).into_bytes()) });
    }
    static auto make_in(ref<str> text, const ArcAllocator& allocator)
        -> Result<HeaderName, HeaderError> {
        rstd_try(validate(text));
        return Ok(HeaderName { detail::HeaderBytes::copy_in(text.as_bytes(), allocator) });
    }
    auto as_str() const noexcept -> ref<str> {
        [[unsafe]] { return rstd::str_::from_utf8_unchecked(text_.as_slice()); }
    }
    auto clone() const -> HeaderName { return HeaderName { text_.clone() }; }
    auto clone_in(const ArcAllocator& allocator) const -> HeaderName {
        return HeaderName { detail::HeaderBytes::copy_in(text_.as_slice(), allocator) };
    }
    auto matches(ref<str> name) const noexcept -> bool {
        return ascii_equal(text_.as_slice(), name);
    }
};
class HeaderValue : public Clone::Members<HeaderValue> {
    detail::HeaderBytes bytes_;
    explicit HeaderValue(detail::HeaderBytes bytes): bytes_(rstd::move(bytes)) {}

    static auto validate(slice<u8> bytes) noexcept(! rstd::panic_::can_unwind)
        -> Result<empty, HeaderError> {
        usize offset {};
        for (auto byte : bytes) {
            if (! (byte == u8('\t') || (byte >= u8(32) && byte != u8(127))))
                return Err(HeaderError::InvalidValue().at(offset));
            ++offset;
        }
        return Ok(empty {});
    }

public:
    static auto make(slice<u8> bytes) noexcept(! rstd::panic_::can_unwind)
        -> Result<HeaderValue, HeaderError> {
        rstd_try(validate(bytes));
        return Ok(HeaderValue { detail::HeaderBytes::copy(bytes) });
    }
    static auto make(Vec<u8> bytes) noexcept(! rstd::panic_::can_unwind)
        -> Result<HeaderValue, HeaderError> {
        rstd_try(validate(bytes.as_slice()));
        return Ok(HeaderValue { detail::HeaderBytes::Global(rstd::move(bytes)) });
    }
    static auto make_in(slice<u8> bytes, const ArcAllocator& allocator)
        -> Result<HeaderValue, HeaderError> {
        rstd_try(validate(bytes));
        return Ok(HeaderValue { detail::HeaderBytes::copy_in(bytes, allocator) });
    }
    auto as_slice() const noexcept -> slice<u8> { return bytes_.as_slice(); }
    auto clone() const -> HeaderValue { return HeaderValue { bytes_.clone() }; }
    auto clone_in(const ArcAllocator& allocator) const -> HeaderValue {
        return HeaderValue { detail::HeaderBytes::copy_in(as_slice(), allocator) };
    }
    auto operator[](usize index) const noexcept(! rstd::panic_::can_unwind) -> u8 {
        return u8(as_slice()[index]);
    }
    auto to_str() const noexcept -> Result<ref<str>, HeaderError> {
        auto text = rstd::str_::from_utf8(bytes_.as_slice());
        if (text.is_err()) return Err(HeaderError::InvalidText());
        return Ok(*text);
    }
    auto tokens() const noexcept(! rstd::panic_::can_unwind) -> Result<Vec<String>, HeaderError> {
        rstd::parse::TextCursor cursor { rstd::parse::Input<u8>(bytes_.as_slice()) };
        Vec<String>             result;
        auto                    whitespace = [](u8 byte) {
            return byte == u8(' ') || byte == u8('\t');
        };
        for (;;) {
            (void)rstd::parse::consume_while(cursor, whitespace);
            if (cursor.is_eof()) break;
            if (rstd::parse::consume_literal(cursor, ","_str).is_some()) continue;
            auto token = rstd::parse::consume_while_one(cursor, token_byte);
            if (token.is_none()) return Err(HeaderError::InvalidValue().at(cursor.position()));
            result.push(String::make(rstd::str_::from_utf8(cursor.view(*token)).unwrap()));
            (void)rstd::parse::consume_while(cursor, whitespace);
            if (cursor.is_eof()) break;
            if (rstd::parse::consume_literal(cursor, ","_str).is_none())
                return Err(HeaderError::InvalidValue().at(cursor.position()));
        }
        if (result.is_empty()) return Err(HeaderError::InvalidValue());
        return Ok(rstd::move(result));
    }
};
struct Header : public Clone::Members<Header> {
    HeaderName  name;
    HeaderValue value;
    Header(HeaderName name, HeaderValue value): name(rstd::move(name)), value(rstd::move(value)) {}
    auto clone() const -> Header { return Header { name.clone(), value.clone() }; }
    auto clone_in(const ArcAllocator& allocator) const -> Header {
        return { name.clone_in(allocator), value.clone_in(allocator) };
    }
    static auto make(ref<str> name, slice<u8> value) noexcept(! rstd::panic_::can_unwind)
        -> Result<Header, HeaderError> {
        auto parsed_name  = rstd_try(HeaderName::make(name));
        auto parsed_value = rstd_try(HeaderValue::make(value));
        return Ok(Header { rstd::move(parsed_name), rstd::move(parsed_value) });
    }
    static auto make_in(ref<str> name, slice<u8> value, const ArcAllocator& allocator)
        -> Result<Header, HeaderError> {
        auto parsed_name  = rstd_try(HeaderName::make_in(name, allocator));
        auto parsed_value = rstd_try(HeaderValue::make_in(value, allocator));
        return Ok(Header { rstd::move(parsed_name), rstd::move(parsed_value) });
    }
    static auto make(String name, Vec<u8> value) noexcept(! rstd::panic_::can_unwind)
        -> Result<Header, HeaderError> {
        auto parsed_name  = rstd_try(HeaderName::make(rstd::move(name)));
        auto parsed_value = rstd_try(HeaderValue::make(rstd::move(value)));
        return Ok(Header { rstd::move(parsed_name), rstd::move(parsed_value) });
    }
    // The caller owns line framing; this consumes a field without CR/LF.
    static auto parse_line(slice<u8> bytes) noexcept(! rstd::panic_::can_unwind)
        -> Result<Header, HeaderError> {
        rstd::parse::TextCursor cursor { rstd::parse::Input<u8>(bytes) };
        auto                    name = rstd::parse::consume_while_one(cursor, token_byte);
        if (name.is_none() || ! rstd::parse::consume_literal(cursor, ":"_str))
            return Err(HeaderError::InvalidName().at(cursor.position()));
        auto text = cursor.text(*name);
        if (text.is_err()) return Err(HeaderError::InvalidName());
        auto ows = [](u8 byte) {
            return byte == u8(' ') || byte == u8('\t');
        };
        rstd::parse::consume_while(cursor, ows);
        auto end = bytes.len();
        while (end > cursor.position() && ows(bytes[end - usize(1)])) --end;
        auto value        = bytes.subslice(cursor.position(), end - cursor.position());
        auto parsed_name  = HeaderName { detail::HeaderBytes::copy(text->as_bytes()) };
        auto parsed_value = HeaderValue::make(value);
        if (parsed_value.is_err()) {
            auto error  = rstd::move(parsed_value).unwrap_err();
            auto offset = cursor.position() + error.offset();
            return Err(rstd::move(error).at(offset));
        }
        return Ok(Header { rstd::move(parsed_name), rstd::move(parsed_value).unwrap() });
    }
};
struct HeaderField {
    ref<str> name;
    ref<str> value;
};

class Headers : public Clone::Members<Headers> {
    Vec<Header, ArcAllocator> fields_;

    explicit Headers(Vec<Header, ArcAllocator> fields): fields_(rstd::move(fields)) {}

public:
    Headers() = default;

    static auto make_in(ArcAllocator allocator) -> Headers {
        return Headers(Vec<Header, ArcAllocator>::make_in(rstd::move(allocator)));
    }

    static auto make(initializer_list<HeaderField> fields) noexcept(! rstd::panic_::can_unwind)
        -> Result<Headers, HeaderError> {
        return make(fields, SharedAllocator {});
    }

    static auto make(initializer_list<HeaderField> fields, SharedAllocator allocator)
        -> Result<Headers, HeaderError> {
        ArcAllocator owner;
        if (allocator.as_ref() != ::alloc::allocator_ref(::alloc::GLOBAL))
            owner = rstd::sync::Arc<empty>::make_in(rstd::move(allocator)).allocator_owner();
        Headers headers(
            Vec<Header, ArcAllocator>::with_capacity_in(usize(fields.size()), rstd::move(owner)));
        for (const auto& field : fields) rstd_try(headers.add(field.name, field.value));
        return Ok(rstd::move(headers));
    }

    void push(Header header) { fields_.push(rstd::move(header)); }
    auto add(ref<str> name, HeaderValue value) -> Result<empty, HeaderError> {
        auto parsed = rstd_try(HeaderName::make_in(name, fields_.allocator()));
        push(Header { rstd::move(parsed), rstd::move(value) });
        return Ok(empty {});
    }
    auto add(ref<str> name, ref<str> value) -> Result<empty, HeaderError> {
        push(rstd_try(Header::make_in(name, value.as_bytes(), fields_.allocator())));
        return Ok(empty {});
    }
    auto set(ref<str> name, HeaderValue value) -> Result<empty, HeaderError> {
        auto parsed = rstd_try(HeaderName::make_in(name, fields_.allocator()));
        remove(name);
        push(Header { rstd::move(parsed), rstd::move(value) });
        return Ok(empty {});
    }
    auto set(ref<str> name, ref<str> value) -> Result<empty, HeaderError> {
        auto field = rstd_try(Header::make_in(name, value.as_bytes(), fields_.allocator()));
        remove(name);
        push(rstd::move(field));
        return Ok(empty {});
    }
    auto remove(ref<str> name) noexcept -> usize {
        auto previous = len();
        fields_.retain([name](const Header& field) noexcept {
            return ! field.name.matches(name);
        });
        return previous - len();
    }
    auto contains(ref<str> name) const noexcept -> bool {
        for (const auto& field : fields_)
            if (field.name.matches(name)) return true;
        return false;
    }
    auto get(ref<str> name) const noexcept -> Option<ref<HeaderValue>> {
        for (const auto& field : fields_)
            if (field.name.matches(name)) return Some(ref<HeaderValue>::from_ref(field.value));
        return None();
    }
    auto clone() const -> Headers { return Headers(fields_.clone()); }
    auto clone_in(const ArcAllocator& allocator) const -> Headers {
        Headers result(Vec<Header, ArcAllocator>::with_capacity_in(len(), allocator.clone()));
        for (const auto& field : fields_) result.push(field.clone_in(allocator));
        return result;
    }
    auto is_empty() const noexcept -> bool { return fields_.is_empty(); }
    void clear() { fields_.clear(); }
    auto len() const noexcept -> usize { return fields_.len(); }
    auto as_slice() const noexcept -> slice<Header> { return fields_.as_slice(); }
    auto begin() const { return fields_.begin(); }
    auto end() const { return fields_.end(); }
    auto operator[](usize index) const noexcept(! rstd::panic_::can_unwind) -> const Header& {
        return fields_[index];
    }
    // Returned views borrow this collection and are invalidated by mutation.
    auto get_all(ref<str> name) const noexcept(! rstd::panic_::can_unwind)
        -> Vec<ref<HeaderValue>> {
        Vec<ref<HeaderValue>> result;
        for (const auto& field : fields_)
            if (field.name.matches(name)) result.push(ref<HeaderValue>::from_ref(field.value));
        return result;
    }
    auto get_unique(ref<str> name) const noexcept -> Result<Option<ref<HeaderValue>>, HeaderError> {
        Option<ref<HeaderValue>> result;
        for (const auto& field : fields_) {
            if (! field.name.matches(name)) continue;
            if (result.is_some()) return Err(HeaderError::Duplicate());
            result = Some(ref<HeaderValue>::from_ref(field.value));
        }
        return Ok(result);
    }
    auto get_unique_text(ref<str> name) const noexcept -> Result<Option<ref<str>>, HeaderError> {
        auto field = rstd_try(get_unique(name));
        if (field.is_none()) return Ok<Option<ref<str>>>(None());
        return Ok(Some(rstd_try((*field)->to_str())));
    }
};
} // namespace lihttpto

namespace rstd
{
export template<>
struct Impl<fmt::Debug, lihttpto::HeaderName> : ImplBase<lihttpto::HeaderName> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        auto text = this->self().as_str();
        return as<fmt::Debug>(text).fmt(formatter);
    }
};
export template<>
struct Impl<fmt::Debug, lihttpto::HeaderValue> : ImplBase<lihttpto::HeaderValue> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        auto bytes = this->self().as_slice();
        return as<fmt::Debug>(bytes).fmt(formatter);
    }
};
export template<>
struct Impl<fmt::Debug, lihttpto::Header> : ImplBase<lihttpto::Header> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        const auto&      header = this->self();
        fmt::DebugStruct output(formatter, "Header"_str);
        return output.field("name"_str, header.name).field("value"_str, header.value).finish();
    }
};
export template<>
struct Impl<fmt::Debug, lihttpto::Headers> : ImplBase<lihttpto::Headers> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        auto fields = this->self().as_slice();
        return as<fmt::Debug>(fields).fmt(formatter);
    }
};
export template<>
struct Impl<fmt::Display, lihttpto::HeaderError> : ImplBase<lihttpto::HeaderError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        const auto& error = this->self();
        auto        text  = error.is_InvalidName()    ? "invalid HTTP field name"_str
                            : error.is_InvalidValue() ? "invalid HTTP field value"_str
                            : error.is_InvalidText()  ? "HTTP field is not UTF-8"_str
                                                      : "duplicate HTTP field"_str;
        return formatter.write_raw(text.data(), text.len().to_primitive());
    }
};
export template<>
struct Impl<fmt::Debug, lihttpto::HeaderError> : ImplBase<lihttpto::HeaderError> {
    auto fmt(fmt::Formatter& formatter) const -> bool {
        return as<fmt::Display>(this->self()).fmt(formatter);
    }
};
export template<>
struct Impl<error::Error, lihttpto::HeaderError> {};
} // namespace rstd
