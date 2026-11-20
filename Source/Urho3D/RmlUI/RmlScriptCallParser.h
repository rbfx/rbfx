// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

// This header depends only on the C++ standard library.
// It parses the text of a script call in a markup attribute.

#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace Urho3D
{

namespace Detail
{

/// Kind of a parsed argument.
enum class ParsedArgKind
{
    Int,
    Float,
    Bool,
    String,
    Event,
    This,
    Target,
    Document,
    ElementId
};

/// One parsed argument. For String and ElementId, text_ holds the value.
struct ParsedArg
{
    ParsedArgKind kind_{};
    std::int64_t int_{};
    double float_{};
    bool bool_{};
    std::string text_;
};

/// Result of a script call parse.
struct ParsedCall
{
    std::string function_;
    std::vector<ParsedArg> args_;
};

/// Syntax error of a script call.
struct ParseCallError
{
    /// Byte offset in the input text.
    std::size_t position_{};
    std::string message_;
};

namespace ScriptCallParserImpl
{

inline bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
inline bool IsDigit(char c) { return c >= '0' && c <= '9'; }
inline bool IsIdentStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
inline bool IsIdentChar(char c) { return IsIdentStart(c) || IsDigit(c); }

class Parser
{
public:
    Parser(std::string_view text, ParsedCall& call, ParseCallError& error)
        : text_(text)
        , call_(call)
        , error_(error)
    {
    }

    bool Run()
    {
        SkipSpace();
        if (!ParseIdent(call_.function_))
            return Fail("function name expected");
        SkipSpace();
        if (pos_ < text_.size() && text_[pos_] == '(')
        {
            ++pos_;
            SkipSpace();
            if (pos_ < text_.size() && text_[pos_] == ')')
            {
                ++pos_;
            }
            else
            {
                for (;;)
                {
                    SkipSpace();
                    if (!ParseArg())
                        return false;
                    SkipSpace();
                    if (pos_ >= text_.size())
                        return Fail("')' expected");
                    if (text_[pos_] == ',')
                    {
                        ++pos_;
                        continue;
                    }
                    if (text_[pos_] == ')')
                    {
                        ++pos_;
                        break;
                    }
                    return Fail("',' or ')' expected");
                }
            }
            SkipSpace();
        }
        if (pos_ != text_.size())
            return Fail("unexpected text after the call");
        return true;
    }

private:
    bool Fail(const char* message)
    {
        error_.position_ = pos_;
        error_.message_ = message;
        return false;
    }

    void SkipSpace()
    {
        while (pos_ < text_.size() && IsSpace(text_[pos_]))
            ++pos_;
    }

    bool ParseIdent(std::string& out)
    {
        if (pos_ >= text_.size() || !IsIdentStart(text_[pos_]))
            return false;
        const std::size_t begin = pos_;
        while (pos_ < text_.size() && IsIdentChar(text_[pos_]))
            ++pos_;
        out.assign(text_.substr(begin, pos_ - begin));
        return true;
    }

    bool ParseArg()
    {
        if (pos_ >= text_.size())
            return Fail("argument expected");
        const char c = text_[pos_];
        ParsedArg arg;
        if (c == '\'')
        {
            if (!ParseString(arg.text_))
                return false;
            arg.kind_ = ParsedArgKind::String;
        }
        else if (c == '-' || IsDigit(c))
        {
            if (!ParseNumber(arg))
                return false;
        }
        else if (c == '#')
        {
            ++pos_;
            // RML ids may contain hyphens and may start with a digit.
            const std::size_t idBegin = pos_;
            while (pos_ < text_.size() && (IsIdentChar(text_[pos_]) || text_[pos_] == '-'))
                ++pos_;
            if (pos_ == idBegin)
                return Fail("element id expected after '#'");
            arg.text_.assign(text_.substr(idBegin, pos_ - idBegin));
            arg.kind_ = ParsedArgKind::ElementId;
        }
        else if (IsIdentStart(c))
        {
            const std::size_t begin = pos_;
            std::string word;
            ParseIdent(word);
            if (word == "true" || word == "false")
            {
                arg.kind_ = ParsedArgKind::Bool;
                arg.bool_ = word == "true";
            }
            else if (word == "event")
                arg.kind_ = ParsedArgKind::Event;
            else if (word == "this")
                arg.kind_ = ParsedArgKind::This;
            else if (word == "target")
                arg.kind_ = ParsedArgKind::Target;
            else if (word == "document")
                arg.kind_ = ParsedArgKind::Document;
            else
            {
                pos_ = begin;
                return Fail("unknown identifier as argument");
            }
        }
        else
            return Fail("argument expected");
        call_.args_.push_back(std::move(arg));
        return true;
    }

    bool ParseString(std::string& out)
    {
        const std::size_t open = pos_;
        ++pos_;
        while (pos_ < text_.size())
        {
            const char c = text_[pos_];
            if (c == '\\')
            {
                if (pos_ + 1 >= text_.size())
                    break;
                const char next = text_[pos_ + 1];
                if (next != '\'' && next != '\\')
                    return Fail("invalid escape sequence");
                out += next;
                pos_ += 2;
            }
            else if (c == '\'')
            {
                ++pos_;
                return true;
            }
            else
            {
                out += c;
                ++pos_;
            }
        }
        pos_ = open;
        return Fail("unclosed string");
    }

    bool ParseNumber(ParsedArg& arg)
    {
        const std::size_t begin = pos_;
        if (text_[pos_] == '-')
            ++pos_;
        const std::size_t digitsBegin = pos_;
        while (pos_ < text_.size() && IsDigit(text_[pos_]))
            ++pos_;
        if (pos_ == digitsBegin)
        {
            return Fail("digit expected");
        }
        bool isFloat = false;
        if (pos_ < text_.size() && text_[pos_] == '.')
        {
            isFloat = true;
            ++pos_;
            while (pos_ < text_.size() && IsDigit(text_[pos_]))
                ++pos_;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E'))
        {
            isFloat = true;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-'))
                ++pos_;
            const std::size_t expBegin = pos_;
            while (pos_ < text_.size() && IsDigit(text_[pos_]))
                ++pos_;
            if (pos_ == expBegin)
                return Fail("exponent digits expected");
        }
        if (pos_ < text_.size() && (IsIdentChar(text_[pos_]) || text_[pos_] == '.'))
            return Fail("invalid number");

        const std::string number(text_.substr(begin, pos_ - begin));
        if (isFloat)
        {
            arg.kind_ = ParsedArgKind::Float;
            // from_chars is locale independent. A value out of range is a syntax error.
            double value = 0.0;
            const auto result = std::from_chars(number.data(), number.data() + number.size(), value);
            if (result.ec != std::errc())
            {
                pos_ = begin;
                return Fail("number out of range");
            }
            arg.float_ = value;
        }
        else
        {
            errno = 0;
            const long long value = std::strtoll(number.c_str(), nullptr, 10);
            if (errno != 0)
            {
                pos_ = begin;
                return Fail("integer out of range");
            }
            arg.kind_ = ParsedArgKind::Int;
            arg.int_ = value;
        }
        return true;
    }

    std::string_view text_;
    ParsedCall& call_;
    ParseCallError& error_;
    std::size_t pos_{};
};

} // namespace ScriptCallParserImpl

/// Parse the text of a script call. "play" and "play()" are the same call.
/// Return true on success. On failure, fill the error and return false.
inline bool ParseScriptCall(std::string_view text, ParsedCall& call, ParseCallError& error)
{
    call = ParsedCall{};
    error = ParseCallError{};
    ScriptCallParserImpl::Parser parser(text, call, error);
    return parser.Run();
}

} // namespace Detail

} // namespace Urho3D
