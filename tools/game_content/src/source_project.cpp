// SPDX-License-Identifier: MIT
#include <grandleon/game_content/source_project.hpp>

#include <grandleon/core/content_identity.hpp>
#include <grandleon/simulation/encounter.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

namespace grandleon::game_content {
namespace {

struct Json final {
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json, std::less<>>;
    using Value = std::variant<
        std::nullptr_t, bool, std::int64_t, std::string, Array, Object
    >;
    Value value;
};

class JsonError final : public std::runtime_error {
public:
    JsonError(std::size_t offset, std::string message)
        : std::runtime_error(std::move(message)), offset_(offset) {}
    [[nodiscard]] std::size_t offset() const noexcept { return offset_; }
private:
    std::size_t offset_;
};

class JsonParser final {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    Json parse() {
        whitespace();
        Json result = value();
        whitespace();
        if (position_ != input_.size()) {
            fail("unexpected trailing input");
        }
        return result;
    }

private:
    [[noreturn]] void fail(const char* message) const {
        throw JsonError(position_, message);
    }

    // The four characters JSON calls whitespace, and no others. `std::isspace`
    // would also accept a vertical tab and a form feed, which JSON forbids. It
    // also answers according to the C locale, which a compiler's reading of a
    // document must not depend on.
    static constexpr bool is_whitespace(char character) noexcept {
        return character == ' ' || character == '\t' || character == '\n' ||
               character == '\r';
    }

    void whitespace() {
        while (position_ < input_.size() &&
               is_whitespace(input_[position_])) {
            ++position_;
        }
    }

    bool consume(char expected) {
        if (position_ < input_.size() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    void literal(std::string_view expected) {
        if (input_.substr(position_, expected.size()) != expected) {
            fail("invalid literal");
        }
        position_ += expected.size();
    }

    // Containers recurse once per nesting level, and this parser also runs on
    // the Nintendo 64's small stack, so nesting is capped well below any
    // schema-valid document rather than left to exhaust the stack.
    static constexpr std::size_t maximum_depth = 64;

    Json value() {
        whitespace();
        if (position_ == input_.size()) fail("expected value");
        switch (input_[position_]) {
            case '{': return Json{object()};
            case '[': return Json{array()};
            case '"': return Json{string()};
            case 't': literal("true"); return Json{true};
            case 'f': literal("false"); return Json{false};
            case 'n': literal("null"); return Json{nullptr};
            default: return Json{integer()};
        }
    }

    // Guards one container level for the duration of a member function.
    class DepthGuard final {
    public:
        explicit DepthGuard(JsonParser& parser) : parser_(parser) {
            if (parser_.depth_ >= maximum_depth) {
                parser_.fail("nesting is too deep");
            }
            ++parser_.depth_;
        }
        ~DepthGuard() { --parser_.depth_; }
        DepthGuard(const DepthGuard&) = delete;
        DepthGuard& operator=(const DepthGuard&) = delete;

    private:
        JsonParser& parser_;
    };

    Json::Object object() {
        const DepthGuard depth{*this};
        consume('{');
        whitespace();
        Json::Object result;
        if (consume('}')) return result;
        while (true) {
            whitespace();
            if (position_ == input_.size() || input_[position_] != '"') {
                fail("expected object key");
            }
            std::string key = string();
            whitespace();
            if (!consume(':')) fail("expected ':'");
            if (!result.emplace(std::move(key), value()).second) {
                fail("duplicate object key");
            }
            whitespace();
            if (consume('}')) return result;
            if (!consume(',')) fail("expected ',' or '}'");
        }
    }

    Json::Array array() {
        const DepthGuard depth{*this};
        consume('[');
        whitespace();
        Json::Array result;
        if (consume(']')) return result;
        while (true) {
            result.push_back(value());
            whitespace();
            if (consume(']')) return result;
            if (!consume(',')) fail("expected ',' or ']'");
        }
    }

    static void append_utf8(std::string& out, std::uint32_t codepoint) {
        if (codepoint <= 0x7fU) {
            out.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7ffU) {
            out.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
            out.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else if (codepoint <= 0xffffU) {
            out.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
            out.push_back(
                static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU))
            );
            out.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else {
            out.push_back(static_cast<char>(0xf0U | (codepoint >> 18U)));
            out.push_back(
                static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3fU))
            );
            out.push_back(
                static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU))
            );
            out.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        }
    }

    std::uint32_t hex_quad() {
        if (input_.size() - position_ < 4) fail("incomplete unicode escape");
        std::uint32_t result = 0;
        for (unsigned index = 0; index < 4; ++index) {
            const char character = input_[position_++];
            result <<= 4U;
            if (character >= '0' && character <= '9') {
                result |= static_cast<unsigned>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                result |= static_cast<unsigned>(character - 'a' + 10);
            } else if (character >= 'A' && character <= 'F') {
                result |= static_cast<unsigned>(character - 'A' + 10);
            } else {
                fail("invalid unicode escape");
            }
        }
        return result;
    }

    std::string string() {
        consume('"');
        std::string result;
        while (position_ < input_.size()) {
            const unsigned char character =
                static_cast<unsigned char>(input_[position_++]);
            if (character == '"') return result;
            if (character < 0x20U) fail("control character in string");
            if (character != '\\') {
                result.push_back(static_cast<char>(character));
                continue;
            }
            if (position_ == input_.size()) fail("incomplete escape");
            switch (input_[position_++]) {
                case '"': result.push_back('"'); break;
                case '\\': result.push_back('\\'); break;
                case '/': result.push_back('/'); break;
                case 'b': result.push_back('\b'); break;
                case 'f': result.push_back('\f'); break;
                case 'n': result.push_back('\n'); break;
                case 'r': result.push_back('\r'); break;
                case 't': result.push_back('\t'); break;
                case 'u': {
                    std::uint32_t codepoint = hex_quad();
                    if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                        if (input_.size() - position_ < 2 ||
                            input_[position_] != '\\' ||
                            input_[position_ + 1] != 'u') {
                            fail("missing low surrogate");
                        }
                        position_ += 2;
                        const std::uint32_t low = hex_quad();
                        if (low < 0xdc00U || low > 0xdfffU) {
                            fail("invalid low surrogate");
                        }
                        codepoint =
                            0x10000U + ((codepoint - 0xd800U) << 10U) +
                            (low - 0xdc00U);
                    } else if (codepoint >= 0xdc00U &&
                               codepoint <= 0xdfffU) {
                        fail("unexpected low surrogate");
                    }
                    append_utf8(result, codepoint);
                    break;
                }
                default: fail("invalid escape");
            }
        }
        fail("unterminated string");
    }

    std::int64_t integer() {
        const std::size_t begin = position_;
        consume('-');
        if (position_ == input_.size()) fail("invalid number");
        if (input_[position_] == '0') {
            ++position_;
            if (position_ < input_.size() &&
                std::isdigit(static_cast<unsigned char>(input_[position_]))) {
                fail("leading zero in number");
            }
        } else {
            if (!std::isdigit(static_cast<unsigned char>(input_[position_]))) {
                fail("invalid value");
            }
            while (position_ < input_.size() &&
                   std::isdigit(
                       static_cast<unsigned char>(input_[position_]))) {
                ++position_;
            }
        }
        if (position_ < input_.size() &&
            (input_[position_] == '.' || input_[position_] == 'e' ||
             input_[position_] == 'E')) {
            fail("source numbers must be integers");
        }
        std::int64_t result{};
        const auto parsed = std::from_chars(
            input_.data() + begin, input_.data() + position_, result
        );
        if (parsed.ec != std::errc{}) fail("integer is out of range");
        return result;
    }

    std::string_view input_;
    std::size_t position_{};
    std::size_t depth_{};
};

void append_json_string(std::string& output, std::string_view value) {
    static constexpr char hexadecimal[] = "0123456789abcdef";
    output.push_back('"');
    for (const char byte : value) {
        const auto character = static_cast<unsigned char>(byte);
        switch (character) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (character < 0x20U) {
                    output += "\\u00";
                    output.push_back(hexadecimal[(character >> 4U) & 0x0fU]);
                    output.push_back(hexadecimal[character & 0x0fU]);
                } else {
                    output.push_back(static_cast<char>(character));
                }
                break;
        }
    }
    output.push_back('"');
}

void append_indent(std::string& output, std::size_t depth) {
    output.append(depth * 2U, ' ');
}

void append_json(std::string& output, const Json& value, std::size_t depth) {
    if (std::holds_alternative<std::nullptr_t>(value.value)) {
        output += "null";
    } else if (const auto* boolean = std::get_if<bool>(&value.value)) {
        output += *boolean ? "true" : "false";
    } else if (const auto* integer = std::get_if<std::int64_t>(&value.value)) {
        output += std::to_string(*integer);
    } else if (const auto* text = std::get_if<std::string>(&value.value)) {
        append_json_string(output, *text);
    } else if (const auto* values = std::get_if<Json::Array>(&value.value)) {
        if (values->empty()) {
            output += "[]";
            return;
        }
        output += "[\n";
        for (std::size_t index = 0; index < values->size(); ++index) {
            append_indent(output, depth + 1U);
            append_json(output, (*values)[index], depth + 1U);
            output += index + 1U == values->size() ? "\n" : ",\n";
        }
        append_indent(output, depth);
        output.push_back(']');
    } else {
        const auto& object = std::get<Json::Object>(value.value);
        if (object.empty()) {
            output += "{}";
            return;
        }
        output += "{\n";
        std::size_t index = 0;
        for (const auto& [key, member] : object) {
            append_indent(output, depth + 1U);
            append_json_string(output, key);
            output += ": ";
            append_json(output, member, depth + 1U);
            output += ++index == object.size() ? "\n" : ",\n";
        }
        append_indent(output, depth);
        output.push_back('}');
    }
}

using Object = Json::Object;
using Array = Json::Array;

//: How wide and how tall a board may be, which is what `map.schema.json` says
//: and therefore what the native reader says.
inline constexpr std::int64_t maximum_map_side = 256;

//: How many speakers one scene may name. A line says which of them it belongs
//: to in a single byte, and zero in that byte means "this scene names nobody
//: for this line", so the entries themselves run from one.
inline constexpr std::size_t maximum_cast = 255;

struct Mapper final {
    SourceParseResult result;
    std::map<
        std::pair<std::string, StableId>,
        std::string
    > hashed_ids;

    void error(
        SourceDiagnosticCode code,
        std::string path,
        std::string detail
    ) {
        result.diagnostics.push_back(
            {code, std::move(path), std::move(detail)}
        );
    }

    const Object* object(const Json& value, const std::string& path) {
        const auto* found = std::get_if<Object>(&value.value);
        if (found == nullptr) {
            error(SourceDiagnosticCode::invalid_value, path, "expected object");
        }
        return found;
    }

    const Json* member(
        const Object& value,
        std::string_view key,
        const std::string& path,
        bool required = true
    ) {
        const auto found = value.find(key);
        if (found == value.end()) {
            if (required) {
                error(
                    SourceDiagnosticCode::missing_value,
                    path + "." + std::string(key),
                    "required value is missing"
                );
            }
            return nullptr;
        }
        return &found->second;
    }

    std::optional<std::string> string(
        const Object& value,
        std::string_view key,
        const std::string& path,
        bool required = true
    ) {
        const Json* field = member(value, key, path, required);
        if (field == nullptr) return std::nullopt;
        const auto* found = std::get_if<std::string>(&field->value);
        if (found == nullptr) {
            error(
                SourceDiagnosticCode::invalid_value,
                path + "." + std::string(key),
                "expected string"
            );
            return std::nullopt;
        }
        return *found;
    }

    // One authored number, held to the range the field it lands in admits.
    //
    // The refusal quotes the number the author wrote and the range it missed,
    // rather than naming the bound it broke: an author reading it should be
    // able to fix the file without knowing anything about the type the number
    // ends up in. `because` is for a range whose end would otherwise look
    // arbitrary, and is written as a clause the message can finish with.
    std::optional<std::int64_t> integer(
        const Object& value,
        std::string_view key,
        const std::string& path,
        std::int64_t minimum,
        std::int64_t maximum,
        bool required = true,
        std::string_view because = {}
    ) {
        const Json* field = member(value, key, path, required);
        if (field == nullptr) return std::nullopt;
        const std::string where = path + "." + std::string(key);
        const auto* found = std::get_if<std::int64_t>(&field->value);
        if (found == nullptr) {
            error(
                SourceDiagnosticCode::invalid_value, where,
                "expected a whole number"
            );
            return std::nullopt;
        }
        if (*found < minimum || *found > maximum) {
            error(
                SourceDiagnosticCode::invalid_value, where,
                std::to_string(*found) + " is outside the " +
                    std::to_string(minimum) + " to " +
                    std::to_string(maximum) + " this field admits" +
                    std::string(because)
            );
            return std::nullopt;
        }
        return *found;
    }

    const Array* array(
        const Object& value,
        std::string_view key,
        const std::string& path,
        bool required = true
    ) {
        const Json* field = member(value, key, path, required);
        if (field == nullptr) return nullptr;
        const auto* found = std::get_if<Array>(&field->value);
        if (found == nullptr) {
            error(
                SourceDiagnosticCode::invalid_value,
                path + "." + std::string(key),
                "expected array"
            );
        }
        return found;
    }

    StableId id(
        const Object& value,
        const std::string& category,
        const std::string& path
    ) {
        const auto source_key = string(value, "id", path);
        if (!source_key) return 0;
        const StableId hashed = core::stable_content_id_v1(*source_key);
        auto [found, inserted] = hashed_ids.emplace(
            std::make_pair(category, hashed), *source_key
        );
        if (!inserted && found->second != *source_key) {
            error(
                SourceDiagnosticCode::stable_id_collision,
                path + ".id",
                "'" + *source_key + "' collides with '" + found->second + "'"
            );
        }
        return hashed;
    }

    StableId reference(
        const Object& value,
        std::string_view key,
        const std::string& path,
        bool required = true
    ) {
        const auto source_key = string(value, key, path, required);
        return source_key ? core::stable_content_id_v1(*source_key) : 0;
    }

    std::vector<StableId> references(
        const Object& value,
        std::string_view key,
        const std::string& path
    ) {
        std::vector<StableId> result_ids;
        const Array* values = array(value, key, path, false);
        if (values == nullptr) return result_ids;
        for (std::size_t index = 0; index < values->size(); ++index) {
            const auto* source_key =
                std::get_if<std::string>(&(*values)[index].value);
            if (source_key == nullptr) {
                error(
                    SourceDiagnosticCode::invalid_value,
                    path + "." + std::string(key) + "[" +
                        std::to_string(index) + "]",
                    "expected stable source-key string"
                );
            } else {
                result_ids.push_back(core::stable_content_id_v1(*source_key));
            }
        }
        return result_ids;
    }

    //: The art library's terrain kind of every cell, parallel to
    //: :func:`references`. Resolved here, once, because the identity a cell
    //: carries afterwards is a hash: a presenter cannot recover the authored
    //: name to match keywords against, and must not keep a table of its own.
    std::vector<std::uint8_t> terrain_kinds(
        const Object& value,
        std::string_view key,
        const std::string& path
    ) {
        std::vector<std::uint8_t> kinds;
        const Array* values = array(value, key, path, false);
        if (values == nullptr) return kinds;
        kinds.reserve(values->size());
        for (const Json& cell : *values) {
            const auto* name = std::get_if<std::string>(&cell.value);
            kinds.push_back(
                name == nullptr ? terrain_kind_unknown
                                : terrain_kind_index(*name)
            );
        }
        return kinds;
    }

    template<typename Definition, typename Convert>
    std::vector<Definition> definitions(
        const Object& root,
        std::string_view key,
        bool required,
        Convert convert
    ) {
        std::vector<Definition> result_values;
        const Array* values = array(root, key, "$", required);
        if (values == nullptr) return result_values;
        result_values.reserve(values->size());
        for (std::size_t index = 0; index < values->size(); ++index) {
            const std::string path =
                "$." + std::string(key) + "[" + std::to_string(index) + "]";
            const Object* definition = object((*values)[index], path);
            if (definition != nullptr) {
                result_values.push_back(convert(*definition, path));
            }
        }
        return result_values;
    }
};

// The package identity, read on exactly the terms `common.schema.json`'s
// `packageId` states them: thirty-six characters, lowercase hex, a version
// nibble in `[1-5]` and a variant nibble in `[89ab]`. Held to the same terms
// here rather than left to agree by convention: a project built by a tool that
// skipped the schema must not be able to name itself something no other
// component in the toolchain would accept.
bool parse_uuid(
    std::string_view text,
    std::array<std::uint8_t, 16>& output
) {
    if (text.size() != 36 || text[8] != '-' || text[13] != '-' ||
        text[18] != '-' || text[23] != '-') {
        return false;
    }
    const char version = text[14];
    if (version < '1' || version > '5') return false;
    const char variant = text[19];
    if (variant != '8' && variant != '9' && variant != 'a' &&
        variant != 'b') {
        return false;
    }
    unsigned nibble = 0;
    std::size_t byte_index = 0;
    bool high = true;
    for (char character : text) {
        if (character == '-') continue;
        unsigned value;
        if (character >= '0' && character <= '9') {
            value = static_cast<unsigned>(character - '0');
        } else if (character >= 'a' && character <= 'f') {
            value = static_cast<unsigned>(character - 'a' + 10);
        } else {
            return false;
        }
        if (high) {
            nibble = value << 4U;
        } else {
            if (byte_index >= output.size()) return false;
            output[byte_index++] =
                static_cast<std::uint8_t>(nibble | value);
        }
        high = !high;
    }
    return byte_index == output.size() && high;
}

// Three components of at most 1023, packed ten bits each. A pre-release
// revision (the `-beta` the schema's version pattern also admits) has nowhere
// to go in thirty bits, and dropping the suffix would compile `1.2.3-beta` and
// `1.2.3` to one identical revision. So it is refused here, and the caller says
// so in those words, rather than accepted as something it is not.
std::optional<std::uint32_t> parse_revision(std::string_view text) {
    if (text.find('-') != std::string_view::npos) return std::nullopt;
    std::array<std::uint32_t, 3> parts{};
    std::size_t start = 0;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        // The last component runs to the end of the text: there is no fourth
        // separator, and a hyphen was refused above.
        const std::size_t end =
            index == 2 ? std::string_view::npos : text.find('.', start);
        if (end == std::string_view::npos && index != 2) return std::nullopt;
        const std::string_view part =
            text.substr(start, end == std::string_view::npos
                                   ? text.size() - start
                                   : end - start);
        if (part.empty()) return std::nullopt;
        const auto parsed = std::from_chars(
            part.data(), part.data() + part.size(), parts[index]
        );
        if (parsed.ec != std::errc{} ||
            parsed.ptr != part.data() + part.size() ||
            parts[index] > 1023U) {
            return std::nullopt;
        }
        start = end == std::string_view::npos ? text.size() : end + 1;
    }
    return (parts[0] << 20U) | (parts[1] << 10U) | parts[2];
}

// Where every number the damage arithmetic reads stops, and the clause that
// says why to whoever wrote a bigger one.
//
// The bound is asked for rather than written out. `create_encounter` and
// `engine/package_runtime`'s loader both refuse a stat past it, so a compiler
// keeping a larger copy of its own would emit a package no runtime would open:
// the author would pass the schema, get a `.gpk`, and hear about the number
// from a board that refuses to start. All three asking one constant is what
// keeps the refusal where the author can still see the file.
constexpr std::int64_t damage_stat_maximum = simulation::maximum_stat;

constexpr std::string_view damage_stat_reason =
    ", because the rules add two of these together before subtracting a third "
    "and the total has to fit the number health is kept in";

Stats stats(Mapper& mapper, const Object& owner, const std::string& path) {
    Stats result;
    const Json* field = mapper.member(owner, "baseStats", path);
    if (field == nullptr) return result;
    const Object* values = mapper.object(*field, path + ".baseStats");
    if (values == nullptr) return result;
    const auto health = mapper.integer(
        *values, "health", path + ".baseStats", 1,
        std::numeric_limits<std::int16_t>::max()
    );
    const auto strength = mapper.integer(
        *values, "strength", path + ".baseStats", 0, damage_stat_maximum, true,
        damage_stat_reason
    );
    const auto defense = mapper.integer(
        *values, "defense", path + ".baseStats", 0, damage_stat_maximum, true,
        damage_stat_reason
    );
    const auto movement = mapper.integer(
        *values, "movement", path + ".baseStats", 1,
        std::numeric_limits<std::uint8_t>::max()
    );
    if (health) result.health = static_cast<std::int16_t>(*health);
    if (strength) result.strength = static_cast<std::int16_t>(*strength);
    if (defense) result.defense = static_cast<std::int16_t>(*defense);
    if (movement) result.movement = static_cast<std::uint8_t>(*movement);
    if (mapper.member(*values, "actionPoints", path + ".baseStats", false) !=
        nullptr) {
        const auto points = mapper.integer(
            *values, "actionPoints", path + ".baseStats", 1,
            std::numeric_limits<std::uint8_t>::max()
        );
        if (points) result.action_points = static_cast<std::uint8_t>(*points);
    }
    if (mapper.member(*values, "speed", path + ".baseStats", false) != nullptr) {
        const auto speed = mapper.integer(
            *values, "speed", path + ".baseStats", 1,
            std::numeric_limits<std::uint8_t>::max()
        );
        if (speed) result.speed = static_cast<std::uint8_t>(*speed);
    }
    if (mapper.member(*values, "resistance", path + ".baseStats", false) !=
        nullptr) {
        const auto resistance = mapper.integer(
            *values, "resistance", path + ".baseStats", 0,
            damage_stat_maximum, true, damage_stat_reason
        );
        if (resistance) {
            result.resistance = static_cast<std::int16_t>(*resistance);
        }
    }
    // The richer stat line, each optional and each zero when absent. Zero is
    // not a placeholder here: it is the value at which the hit chance is the
    // weapon's authored accuracy and a cast costs its authored power, so a
    // class that says nothing about them plays exactly as it always did.
    //
    // Only magic stops at the damage bound. The other three are percentage
    // points on a hit chance the rules clamp to nought and a hundred before
    // anything reads it, so they reach no arithmetic that can overflow and the
    // engine asks nothing of them but that they not be negative.
    struct OptionalStat final {
        std::string_view field;
        std::int16_t Stats::*target;
        std::int64_t maximum;
        std::string_view because;
    };
    static constexpr std::int64_t chance_maximum =
        std::numeric_limits<std::int16_t>::max();
    static constexpr std::array<OptionalStat, 4> richer{
        {{"skill", &Stats::skill, chance_maximum, {}},
         {"luck", &Stats::luck, chance_maximum, {}},
         {"evasion", &Stats::evasion, chance_maximum, {}},
         {"magic", &Stats::magic, damage_stat_maximum, damage_stat_reason}}
    };
    for (const OptionalStat& stat : richer) {
        if (mapper.member(*values, stat.field, path + ".baseStats", false) ==
            nullptr) {
            continue;
        }
        const auto authored = mapper.integer(
            *values, stat.field, path + ".baseStats", 0, stat.maximum, true,
            stat.because
        );
        if (authored) {
            result.*stat.target = static_cast<std::int16_t>(*authored);
        }
    }
    return result;
}

void reject_unmapped_runtime_data(
    Mapper& mapper,
    const Json& value,
    const std::string& path
) {
    if (const auto* object = std::get_if<Object>(&value.value)) {
        for (const auto& [key, child] : *object) {
            const std::string child_path = path + "." + key;
            if (key == "extensions" || key == "scriptBindings") {
                bool empty = false;
                if (const auto* child_object =
                        std::get_if<Object>(&child.value)) {
                    empty = child_object->empty();
                } else if (const auto* child_array =
                               std::get_if<Array>(&child.value)) {
                    empty = child_array->empty();
                }
                if (!empty) {
                    mapper.error(
                        SourceDiagnosticCode::unsupported_content,
                        child_path,
                        "runtime extension data cannot be represented in the "
                        "native vertical package"
                    );
                }
            } else {
                reject_unmapped_runtime_data(mapper, child, child_path);
            }
        }
    } else if (const auto* array = std::get_if<Array>(&value.value)) {
        for (std::size_t index = 0; index < array->size(); ++index) {
            reject_unmapped_runtime_data(
                mapper, (*array)[index],
                path + "[" + std::to_string(index) + "]"
            );
        }
    }
}

// One roster member, wherever the author wrote them: the campaign's founding
// company, or the node whose completion brings them in. The shape is the same
// in both places on purpose: a recruit is a member of the company from the
// moment they join and is nothing to it before.
CampaignMember read_member(
    Mapper& mapper,
    const Json& value,
    const std::string& path,
    StableId join_node_id
) {
    CampaignMember member;
    const Object* object = mapper.object(value, path);
    if (object == nullptr) return member;
    member.id = mapper.id(*object, "campaign_members", path);
    const auto name = mapper.string(*object, "name", path);
    if (name) member.name = *name;
    member.unit_type_id = mapper.reference(*object, "unitTypeId", path);
    member.join_node_id = join_node_id;
    const Json* player_nameable =
        mapper.member(*object, "playerNameable", path, false);
    if (player_nameable != nullptr) {
        const auto* flag = std::get_if<bool>(&player_nameable->value);
        if (flag == nullptr) {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                path + ".playerNameable",
                "expected a boolean"
            );
        } else {
            member.player_nameable = *flag;
        }
    }

    member.states_weapon_affinities =
        mapper.member(*object, "weaponAffinityTypeIds", path, false) != nullptr;
    member.weapon_affinities = mapper.references(*object, "weaponAffinityTypeIds", path);
    member.states_starting_weapons =
        mapper.member(*object, "startingWeaponIds", path, false) != nullptr;
    member.starting_weapons = mapper.references(*object, "startingWeaponIds", path);
    if (const auto* copies = mapper.array(*object, "startingWeaponCopies", path, false)) {
        for (std::size_t i = 0; i < copies->size(); ++i) {
            const auto copy_path = path + ".startingWeaponCopies[" + std::to_string(i) + "]";
            if (const auto* copy = mapper.object((*copies)[i], copy_path)) {
                const auto uses = mapper.integer(*copy, "uses", copy_path, 0, UINT16_MAX);
                member.starting_weapon_copies.push_back({
                    mapper.reference(*copy, "id", copy_path),
                    mapper.reference(*copy, "weaponId", copy_path),
                    static_cast<std::uint16_t>(uses.value_or(0))
                });
            }
        }
    }
    member.states_carry_capacity = mapper.member(*object, "carryCapacity", path, false) != nullptr;
    if (member.states_carry_capacity) {
        const auto capacity = mapper.integer(*object, "carryCapacity", path, 0, 64);
        if (capacity) member.carry_capacity = static_cast<std::uint16_t>(*capacity);
    }
    const auto policy = mapper.string(*object, "defeatPolicy", path, false);
    if (policy) {
        if (*policy == "inherit") member.defeat_policy = DefeatPolicy::inherit;
        else if (*policy == "permanent") member.defeat_policy = DefeatPolicy::permanent;
        else if (*policy == "withdraw") member.defeat_policy = DefeatPolicy::withdraw;
        else if (*policy == "loseBattle") member.defeat_policy = DefeatPolicy::lose_battle;
        else mapper.error(SourceDiagnosticCode::invalid_value, path + ".defeatPolicy",
                          "expected inherit, permanent, withdraw, or loseBattle");
    }

    if (const auto level = mapper.integer(*object, "startingLevel", path, 1, core::maximum_starting_level, false)) {
        member.start.level = static_cast<std::uint8_t>(*level);
    }
    if (const auto* fixed = mapper.member(*object, "fixedStartingStats", path, false)) {
        if (const auto* flag = std::get_if<bool>(&fixed->value)) member.start.fixed_stats = *flag;
        else mapper.error(SourceDiagnosticCode::invalid_value, path + ".fixedStartingStats", "expected a boolean");
    }

    // What makes this character more than their class, if the author said
    // anything. Read as written and not checked here: whether a delta is
    // reachable depends on the class it lands on, which this pass does not
    // hold, so the bounds are the compiler's to decide and this is only the
    // reading. A stated object is recorded as stated even when it turns out to
    // hold nothing, because "stated and empty" is a refusal and "omitted" is
    // not, and only this pass can tell them apart.
    const Json* stated = mapper.member(*object, "specificity", path, false);
    if (stated != nullptr) {
        member.states_specificity = true;
        const std::string specificity_path = path + ".specificity";
        const Object* fields = mapper.object(*stated, specificity_path);
        if (fields != nullptr) {
            const Json* stats =
                mapper.member(*fields, "stats", specificity_path, false);
            if (stats != nullptr) {
                const std::string stats_path = specificity_path + ".stats";
                const Object* deltas = mapper.object(*stats, stats_path);
                if (deltas != nullptr) {
                    for (std::size_t index = 0; index < specific_stat_count;
                         ++index) {
                        const std::string_view field = specific_stat_name(
                            static_cast<SpecificStat>(index)
                        );
                        if (mapper.member(
                                *deltas, field, stats_path, false
                            ) == nullptr) {
                            continue;
                        }
                        const auto delta = mapper.integer(
                            *deltas, field, stats_path, -32767, 32767
                        );
                        member.specificity.stated[index] = true;
                        if (delta) {
                            member.specificity.stat_deltas[index] =
                                static_cast<std::int16_t>(*delta);
                        }
                    }
                }
            }
            if (mapper.member(
                    *fields, "rangeBonus", specificity_path, false
                ) != nullptr) {
                const auto bonus = mapper.integer(
                    *fields, "rangeBonus", specificity_path, 1, 32
                );
                if (bonus) {
                    member.specificity.reach_bonus =
                        static_cast<std::uint8_t>(*bonus);
                }
            }
        }
    }
    return member;
}

// One item grant, wherever the author wrote it: the campaign's starting store,
// or the node whose completion puts it there. The shape is the same in both
// places for the same reason a recruit's shape is the same as a founding
// member's: it is the same fact told at two moments.
CampaignItemGrant read_grant(
    Mapper& mapper,
    const Json& value,
    const std::string& path,
    StableId join_node_id
) {
    CampaignItemGrant grant;
    const Object* object = mapper.object(value, path);
    if (object == nullptr) return grant;
    // An item or a weapon, and never both. Neither is read as required
    // separately: a grant naming nothing is refused by the compiler where
    // every other thing wrong with a grant is refused, in a sentence rather
    // than as two missing fields.
    grant.item_id = mapper.reference(*object, "itemId", path, false);
    grant.weapon_id = mapper.reference(*object, "weaponId", path, false);
    const auto quantity = mapper.integer(*object, "quantity", path, 1, 65535);
    if (quantity) grant.quantity = static_cast<std::uint32_t>(*quantity);
    grant.join_node_id = join_node_id;
    return grant;
}

bool valid_source_key(std::string_view value) noexcept;

void read_battle_merchant(Mapper& mapper, const Json& value, const std::string& path,
                          Encounter& encounter) {
    if (encounter.inventory_mode != InventoryMode::carried) {
        mapper.error(SourceDiagnosticCode::invalid_value, path,
                     "a battle merchant needs a carried-inventory campaign");
    }
    const auto* record = mapper.object(value, path);
    if (record == nullptr) return;
    for (const auto& [field, unused] : *record) {
        if (field != "id" && field != "itemId" && field != "x" && field != "y" &&
            field != "price" && field != "stock") {
            mapper.error(SourceDiagnosticCode::invalid_value, path + "." + field,
                         "unknown battle merchant field");
        }
    }
    core::BattleMerchant merchant;
    if (const auto key = mapper.string(*record, "id", path)) {
        if (!valid_source_key(*key)) {
            mapper.error(SourceDiagnosticCode::invalid_value, path + ".id",
                         "battle merchant offer needs a valid stable identity");
        }
        merchant.offer_id = core::stable_content_id_v1(*key);
    }
    merchant.item_id = mapper.reference(*record, "itemId", path);
    merchant.x = static_cast<std::int16_t>(mapper.integer(*record, "x", path, 0, 32767).value_or(0));
    merchant.y = static_cast<std::int16_t>(mapper.integer(*record, "y", path, 0, 32767).value_or(0));
    merchant.price = static_cast<std::uint16_t>(mapper.integer(*record, "price", path, 1, 32767).value_or(0));
    merchant.stock = static_cast<std::uint16_t>(mapper.integer(*record, "stock", path, 1, 65535).value_or(0));
    encounter.battle_merchant = merchant;
}

void read_shop(Mapper& mapper, const Json& value, const std::string& path,
               CampaignNode& node, InventoryMode mode) {
    node.states_shop = true;
    if (node.kind != CampaignNodeKind::encounter || mode != InventoryMode::carried) {
        mapper.error(SourceDiagnosticCode::invalid_value, path,
                     "shops need an encounter in a carried-inventory campaign");
    }
    const auto* shop = mapper.object(value, path);
    if (shop == nullptr) return;
    for (const auto& field : *shop) {
        if (field.first != "offers") mapper.error(SourceDiagnosticCode::invalid_value,
            path + "." + field.first, "unknown shop field");
    }
    const auto* offers = mapper.array(*shop, "offers", path);
    if (offers == nullptr) return;
    if (offers->empty() || offers->size() > 32U) {
        mapper.error(SourceDiagnosticCode::invalid_value, path + ".offers",
                     "a shop needs between 1 and 32 offers");
        return;
    }
    std::set<StableId> identities;
    for (std::size_t index = 0; index < offers->size(); ++index) {
        const auto where = path + ".offers[" + std::to_string(index) + "]";
        const auto* record = mapper.object((*offers)[index], where);
        if (record == nullptr) continue;
        for (const auto& field : *record) {
            if (field.first != "id" && field.first != "itemId" && field.first != "weaponId" &&
                field.first != "price" && field.first != "stock") {
                mapper.error(SourceDiagnosticCode::invalid_value, where + "." + field.first,
                             "unknown shop offer field");
            }
        }
        CampaignShopOffer offer;
        const auto key = mapper.string(*record, "id", where);
        if (key) {
            if (!valid_source_key(*key)) mapper.error(SourceDiagnosticCode::invalid_value,
                where + ".id", "offer needs a valid stable identity");
            offer.id = core::stable_content_id_v1(*key);
            if (!identities.insert(offer.id).second) mapper.error(SourceDiagnosticCode::invalid_value,
                where + ".id", "offer identity is repeated in this shop");
        }
        offer.item_id = mapper.reference(*record, "itemId", where, false);
        offer.weapon_id = mapper.reference(*record, "weaponId", where, false);
        const bool item = record->find("itemId") != record->end();
        const bool weapon = record->find("weaponId") != record->end();
        if (item == weapon) mapper.error(SourceDiagnosticCode::invalid_value, where,
            "an offer names exactly one item or weapon");
        if (item && std::none_of(mapper.result.source.items.begin(), mapper.result.source.items.end(),
                [&](const auto& candidate) { return candidate.id == offer.item_id; })) {
            mapper.error(SourceDiagnosticCode::invalid_value, where + ".itemId", "shop item was not found");
        }
        if (weapon && std::none_of(mapper.result.source.weapons.begin(), mapper.result.source.weapons.end(),
                [&](const auto& candidate) { return candidate.id == offer.weapon_id; })) {
            mapper.error(SourceDiagnosticCode::invalid_value, where + ".weaponId", "shop weapon was not found");
        }
        const auto price = mapper.integer(*record, "price", where, 1, 32767);
        if (price) offer.price = static_cast<std::uint16_t>(*price);
        offer.states_stock = record->find("stock") != record->end();
        if (offer.states_stock) {
            const auto stock = mapper.integer(*record, "stock", where, 1, 65535);
            if (stock) offer.stock = static_cast<std::uint16_t>(*stock);
        }
        node.shop_offers.push_back(offer);
    }
}

}  // namespace

std::string_view source_diagnostic_name(SourceDiagnosticCode code) noexcept {
    switch (code) {
        case SourceDiagnosticCode::invalid_json: return "invalid_json";
        case SourceDiagnosticCode::missing_value: return "missing_value";
        case SourceDiagnosticCode::invalid_value: return "invalid_value";
        case SourceDiagnosticCode::unsupported_content:
            return "unsupported_content";
        case SourceDiagnosticCode::stable_id_collision:
            return "stable_id_collision";
    }
    return "unknown";
}

SourceParseResult parse_source_project_json(std::string_view json) {
    Mapper mapper;
    Json document;
    try {
        document = JsonParser(json).parse();
    } catch (const JsonError& error) {
        mapper.error(
            SourceDiagnosticCode::invalid_json,
            "$",
            "byte " + std::to_string(error.offset()) + ": " + error.what()
        );
        return std::move(mapper.result);
    }
    const Object* root = mapper.object(document, "$");
    if (root == nullptr) return std::move(mapper.result);
    reject_unmapped_runtime_data(mapper, document, "$");

    const auto schema_version = mapper.string(*root, "schemaVersion", "$");
    if (schema_version && *schema_version != supported_source_schema) {
        // Named, both ends, and with the way out. "unsupported" on its own
        // leaves a person holding a file and no idea whether the tools are old,
        // the file is old, or the file was never a project. Those are three
        // different problems with three different answers, and only this end
        // knows which one it is looking at.
        //
        // **Which way out depends on which direction it is**, and offering the
        // wrong one is worse than offering none: an author sent to `upgrade.mjs`
        // with a file from a newer Grandleon is sent to a tool that will refuse
        // them, because going backwards can only be done by throwing something
        // away. `parse_revision` orders the two, because it packs three
        // components monotonically, which is the same arithmetic a comparison
        // needs. An unparseable version falls through to the sentence that
        // promises nothing.
        const auto found = parse_revision(*schema_version);
        const auto reads = parse_revision(supported_source_schema);
        const std::string both =
            "this project was made with source schema " + *schema_version +
            "; this compiler reads " + std::string(supported_source_schema);
        std::string way_out;
        if (found && reads && *found > *reads) {
            way_out =
                ". Upgrade the tools rather than the file: going backwards can "
                "only be done by throwing something away.";
        } else if (found && reads) {
            way_out =
                ". Bring it up with `node tools/source_schema/upgrade.mjs "
                "<project.json>`, or open it in the editor, which offers to.";
        } else {
            way_out = ".";
        }
        mapper.error(
            SourceDiagnosticCode::invalid_value, "$.schemaVersion",
            both + way_out
        );
    }
    const auto package_id = mapper.string(*root, "packageId", "$");
    if (package_id &&
        !parse_uuid(*package_id, mapper.result.source.game_id)) {
        mapper.error(
            SourceDiagnosticCode::invalid_value,
            "$.packageId",
            "expected UUID package identity"
        );
    }
    const auto title = mapper.string(*root, "title", "$");
    if (title) mapper.result.source.title = *title;
    const auto source_language = mapper.string(*root, "sourceLanguage", "$");
    if (source_language) {
        mapper.result.source.source_language = *source_language;
    }
    const Array* translations = mapper.array(*root, "translations", "$", false);
    if (translations != nullptr) {
        std::set<std::string> languages;
        mapper.result.source.translations.reserve(translations->size());
        for (std::size_t catalog_index = 0;
             catalog_index < translations->size(); ++catalog_index) {
            const std::string catalog_path =
                "$.translations[" + std::to_string(catalog_index) + "]";
            const Object* catalog_object =
                mapper.object((*translations)[catalog_index], catalog_path);
            if (catalog_object == nullptr) continue;
            TranslationCatalog catalog;
            const auto language =
                mapper.string(*catalog_object, "language", catalog_path);
            if (language) {
                catalog.language = *language;
                if (*language == mapper.result.source.source_language) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        catalog_path + ".language",
                        "a translation catalog cannot repeat the source language"
                    );
                } else if (!languages.insert(*language).second) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        catalog_path + ".language",
                        "translation language is named more than once"
                    );
                }
            }
            const Array* entries =
                mapper.array(*catalog_object, "entries", catalog_path);
            if (entries != nullptr) {
                std::set<std::string> entry_ids;
                catalog.entries.reserve(entries->size());
                for (std::size_t entry_index = 0;
                     entry_index < entries->size(); ++entry_index) {
                    const std::string entry_path =
                        catalog_path + ".entries[" +
                        std::to_string(entry_index) + "]";
                    const Object* entry_object =
                        mapper.object((*entries)[entry_index], entry_path);
                    if (entry_object == nullptr) continue;
                    TranslationEntry entry;
                    const auto id = mapper.string(*entry_object, "id", entry_path);
                    const auto source =
                        mapper.string(*entry_object, "source", entry_path);
                    const auto text =
                        mapper.string(*entry_object, "text", entry_path);
                    if (id) {
                        entry.id = *id;
                        if (!entry_ids.insert(*id).second) {
                            mapper.error(
                                SourceDiagnosticCode::invalid_value,
                                entry_path + ".id",
                                "translation message is named more than once"
                            );
                        }
                    }
                    if (source) entry.source = *source;
                    if (text) entry.text = *text;
                    if (const auto* fuzzy = mapper.member(*entry_object, "fuzzy", entry_path, false)) {
                        if (const auto* flag = std::get_if<bool>(&fuzzy->value)) {
                            entry.fuzzy = *flag;
                        } else {
                            mapper.error(SourceDiagnosticCode::invalid_value,
                                         entry_path + ".fuzzy", "expected a boolean");
                        }
                    }
                    catalog.entries.push_back(std::move(entry));
                }
            }
            mapper.result.source.translations.push_back(std::move(catalog));
        }
    }
    const auto revision = mapper.string(*root, "contentRevision", "$");
    if (revision) {
        const auto packed = parse_revision(*revision);
        if (packed) {
            mapper.result.source.content_revision = *packed;
        } else {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.contentRevision",
                "revision must have three components of at most 1023; "
                "pre-release revisions are not representable in .gpk yet"
            );
        }
    }
    const auto theme = mapper.string(*root, "themeId", "$", false);
    if (theme) {
        const auto index = theme_index(*theme);
        if (index < theme_count) {
            mapper.result.source.theme = index;
        } else {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.themeId",
                "not a season the art library offers"
            );
        }
    }
    // A game's recommendation for the optional close combat view. The player
    // still owns the final display choice on their machine; this portable bit
    // is what a runtime uses only when no such local choice exists. Omitted is
    // enabled, preserving every project written before the recommendation was
    // authorable.
    const Json* battle_closeups =
        mapper.member(*root, "battleCloseups", "$", false);
    if (battle_closeups != nullptr) {
        const auto* flag = std::get_if<bool>(&battle_closeups->value);
        if (flag == nullptr) {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.battleCloseups",
                "expected a boolean"
            );
        } else {
            mapper.result.source.battle_closeups = *flag;
        }
    }
    const Json* title_screen =
        mapper.member(*root, "titleScreen", "$", false);
    if (title_screen != nullptr) {
        const Object* ts_obj = mapper.object(*title_screen, "$.titleScreen");
        if (ts_obj != nullptr) {
            for (const auto& [key, unused] : *ts_obj) {
                (void)unused;
                if (key != "subtitle" && key != "creditLine" &&
                    key != "emblemId" && key != "typographyStyle" &&
                    key != "paletteId" && key != "backdropId" &&
                    key != "titleMusicId") {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen." + key,
                        "unknown titleScreen field"
                    );
                }
            }
            if (const auto subtitle =
                    mapper.string(*ts_obj, "subtitle", "$.titleScreen", false)) {
                if (subtitle->size() > 256U) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.subtitle",
                        "subtitle exceeds maximum length"
                    );
                } else {
                    mapper.result.source.title_screen.subtitle = *subtitle;
                }
            }
            if (const auto credit =
                    mapper.string(*ts_obj, "creditLine", "$.titleScreen", false)) {
                if (credit->size() > 256U) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.creditLine",
                        "creditLine exceeds maximum length"
                    );
                } else {
                    mapper.result.source.title_screen.credit_line = *credit;
                }
            }
            if (const auto emblem =
                    mapper.string(*ts_obj, "emblemId", "$.titleScreen", false)) {
                const auto index = title_emblem_index(*emblem);
                if (index < title_emblem_count) {
                    mapper.result.source.title_screen.emblem = index;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.emblemId",
                        "not a supported title emblem"
                    );
                }
            }
            if (const auto typography =
                    mapper.string(*ts_obj, "typographyStyle", "$.titleScreen", false)) {
                const auto index = title_typography_index(*typography);
                if (index < title_typography_count) {
                    mapper.result.source.title_screen.typography = index;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.typographyStyle",
                        "not a supported title typography style"
                    );
                }
            }
            if (const auto palette =
                    mapper.string(*ts_obj, "paletteId", "$.titleScreen", false)) {
                const auto index = title_palette_index(*palette);
                if (index < title_palette_count) {
                    mapper.result.source.title_screen.palette = index;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.paletteId",
                        "not a supported title palette"
                    );
                }
            }
            if (const auto backdrop =
                    mapper.string(*ts_obj, "backdropId", "$.titleScreen", false)) {
                const auto index = title_backdrop_index(*backdrop);
                if (index < title_backdrop_count) {
                    mapper.result.source.title_screen.backdrop = index;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.backdropId",
                        "not a supported title backdrop"
                    );
                }
            }
            if (const auto music =
                    mapper.string(*ts_obj, "titleMusicId", "$.titleScreen", false)) {
                const auto index = title_music_index(*music);
                if (index < title_music_count) {
                    mapper.result.source.title_screen.title_music = index;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        "$.titleScreen.titleMusicId",
                        "not a supported title music track"
                    );
                }
            }
        }
    }
    const auto character_style =
        mapper.string(*root, "characterStyleId", "$", false);
    if (character_style) {
        const auto index = character_style_index(*character_style);
        if (index < character_style_count) {
            mapper.result.source.character_style = index;
        } else {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.characterStyleId",
                "not a character style the art library offers"
            );
        }
    }
    const auto character_figure =
        mapper.string(*root, "characterFigureId", "$", false);
    if (character_figure) {
        const auto index = character_figure_index(*character_figure);
        if (index < character_figure_count) {
            mapper.result.source.character_figure = index;
        } else {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.characterFigureId",
                "not a figure the art library draws"
            );
        }
    }
    // The order every battle takes that does not state one of its own. It is
    // resolved here and carried no further than the encounters below: the
    // package records each encounter's resolved order and nothing about how it
    // was reached, so a project that states no default compiles to the bytes it
    // always did.
    TurnOrder default_turn_order = TurnOrder::alternating;
    const auto project_order =
        mapper.string(*root, "defaultTurnOrder", "$", false);
    if (project_order) {
        if (*project_order == "alternating") {
            default_turn_order = TurnOrder::alternating;
        } else if (*project_order == "sideBlocks") {
            default_turn_order = TurnOrder::side_blocks;
        } else if (*project_order == "initiative") {
            default_turn_order = TurnOrder::initiative;
        } else {
            // Refused rather than replaced: a reader that quietly ran
            // alternating would hide a misspelling that changes every battle.
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.defaultTurnOrder",
                "expected 'alternating', 'sideBlocks', or 'initiative'"
            );
        }
    }
    // What a fall costs the company. Unlike the turn order above, this one is
    // not resolved away here: it is carried on the source and written on every
    // campaign record, because the campaign is what holds a company and a
    // company is what a fall takes from. A project that states nothing leaves
    // it permanent and its campaign records unchanged, byte for byte.
    const auto character_loss =
        mapper.string(*root, "characterLoss", "$", false);
    if (character_loss) {
        if (*character_loss == "permanent") {
            mapper.result.source.character_loss = CharacterLoss::permanent;
        } else if (*character_loss == "recoverable") {
            mapper.result.source.character_loss = CharacterLoss::recoverable;
        } else {
            // Refused rather than replaced, for the reason the turn order
            // above is: a reader that quietly fell back to permanent loss
            // would hide a misspelling that costs a player their characters.
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.characterLoss",
                "expected 'permanent' or 'recoverable'"
            );
        }
    }
    // And whether anybody in the company can fall at all. A testing aid, and
    // read here beside the rule it is not a value of, because it travels the
    // same road: declared once by the project, written on every campaign
    // record, and read back by whoever holds the package. Omitted is nobody
    // protected, which is what every project before this said.
    const Json* invulnerable =
        mapper.member(*root, "invulnerableForTesting", "$", false);
    if (invulnerable != nullptr) {
        const auto* flag = std::get_if<bool>(&invulnerable->value);
        if (flag == nullptr) {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.invulnerableForTesting",
                "expected a boolean"
            );
        } else {
            mapper.result.source.invulnerable_for_testing = *flag;
        }
    }
    if (const Json* statistics = mapper.member(*root, "showEndStatistics", "$", false)) {
        if (const auto* flag = std::get_if<bool>(&statistics->value)) {
            mapper.result.source.show_end_statistics = *flag;
        } else {
            mapper.error(
                SourceDiagnosticCode::invalid_value,
                "$.showEndStatistics",
                "expected a boolean"
            );
        }
    }
    // What the better weapon is worth. Both halves are required together by
    // the schema, so a stated advantage always has both and an omitted one has
    // neither, which is the zero every game meant before this existed.
    if (const Json* retry = mapper.member(*root, "allowBattleRetry", "$", false)) {
        if (const auto* flag = std::get_if<bool>(&retry->value)) {
            mapper.result.source.allow_battle_retry = *flag;
        } else {
            mapper.error(SourceDiagnosticCode::invalid_value, "$.allowBattleRetry", "expected a boolean");
        }
    }

    const Json* advantage = mapper.member(*root, "weaponAdvantage", "$", false);
    if (advantage != nullptr) {
        const Object* fields = mapper.object(*advantage, "$.weaponAdvantage");
        if (fields != nullptr) {
            const auto damage = mapper.integer(
                *fields, "damage", "$.weaponAdvantage", 0, 999
            );
            const auto accuracy = mapper.integer(
                *fields, "accuracy", "$.weaponAdvantage", 0, 100
            );
            if (damage) {
                mapper.result.source.weapon_advantage.damage =
                    static_cast<std::int16_t>(*damage);
            }
            if (accuracy) {
                mapper.result.source.weapon_advantage.accuracy =
                    static_cast<std::uint8_t>(*accuracy);
            }
        }
    }
    if (const auto* authored = mapper.member(*root, "roleMatchups", "$", false)) {
        const std::string path = "$.roleMatchups";
        if (const auto* fields = mapper.object(*authored, path)) {
            auto& rule = mapper.result.source.role_matchups;
            const auto damage = mapper.integer(*fields, "damage", path, 1, core::RoleMatchups::maximum_damage);
            if (damage) rule.damage = static_cast<std::int16_t>(*damage);
            if (const auto* enabled = mapper.member(*fields, "enabled", path, false)) {
                if (const auto* value = std::get_if<bool>(&enabled->value)) {
                    mapper.result.source.role_matchups_enabled = *value;
                } else {
                    mapper.error(SourceDiagnosticCode::invalid_value, path + ".enabled", "expected a boolean");
                }
            }
            if (const auto* pairs = mapper.array(*fields, "pairs", path)) {
                for (std::size_t index = 0; index < pairs->size(); ++index) {
                    const auto pair_path = path + ".pairs[" + std::to_string(index) + "]";
                    if (const auto* pair = mapper.object((*pairs)[index], pair_path)) {
                        rule.pairs.push_back({mapper.reference(*pair, "strongRoleId", pair_path),
                                              mapper.reference(*pair, "weakRoleId", pair_path)});
                    }
                }
            }
        }
    }
    mapper.result.source.required_engine = {{0, 1, 0}, {0, 1, 99}};

    mapper.result.source.weapon_types =
        mapper.definitions<WeaponType>(
            *root, "weaponTypes", false,
            [&mapper](const Object& value, const std::string& path) {
                WeaponType result;
                result.id = mapper.id(value, "weaponTypes", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                result.strong_against = mapper.references(
                    value, "strongAgainst", path
                );
                return result;
            }
        );
    mapper.result.source.item_types =
        mapper.definitions<ItemType>(
            *root, "itemTypes", false,
            [&mapper](const Object& value, const std::string& path) {
                ItemType result;
                result.id = mapper.id(value, "itemTypes", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                return result;
            }
        );
    mapper.result.source.classes =
        mapper.definitions<UnitClass>(
            *root, "classes", true,
            [&mapper](const Object& value, const std::string& path) {
                UnitClass result;
                result.id = mapper.id(value, "classes", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                result.base_stats = stats(mapper, value, path);
                const Json* after = mapper.member(
                    value, "actsAfterAttacking", path, false
                );
                if (after != nullptr) {
                    const auto* flag = std::get_if<bool>(&after->value);
                    if (flag == nullptr) {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".actsAfterAttacking",
                            "expected a boolean"
                        );
                    } else {
                        result.acts_after_attacking = *flag;
                    }
                }
                // Stating an allowance and stating none are different facts,
                // and the vector alone cannot tell them apart: both come out
                // empty. Omitted is unrestricted access; present and empty
                // permits no weapon type at all.
                result.states_allowed_weapon_types =
                    mapper.member(
                        value, "allowedWeaponTypeIds", path, false
                    ) != nullptr;
                result.allowed_weapon_types = mapper.references(
                    value, "allowedWeaponTypeIds", path
                );
                // What this class crosses. Omitted is a walker, which is what
                // every class authored before terrain could stop anyone is.
                const Json* traversal =
                    mapper.member(value, "traversal", path, false);
                if (traversal != nullptr) {
                    const Object* fields =
                        mapper.object(*traversal, path + ".traversal");
                    if (fields != nullptr) {
                        const std::string traversal_path = path + ".traversal";
                        const Json* flying = mapper.member(
                            *fields, "flying", traversal_path, false
                        );
                        if (flying != nullptr) {
                            const auto* wings =
                                std::get_if<bool>(&flying->value);
                            if (wings == nullptr) {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    traversal_path + ".flying",
                                    "expected a boolean"
                                );
                            } else if (*wings) {
                                result.crossings = static_cast<std::uint8_t>(
                                    result.crossings | crossing_every
                                );
                            }
                        }
                        const Array* crossings = mapper.array(
                            *fields, "crossings", traversal_path, false
                        );
                        if (crossings != nullptr) {
                            for (std::size_t index = 0;
                                 index < crossings->size(); ++index) {
                                const auto* named = std::get_if<std::string>(
                                    &(*crossings)[index].value
                                );
                                const std::uint8_t bit =
                                    named == nullptr
                                        ? crossing_none
                                        : crossing_bit(*named);
                                if (bit == crossing_none) {
                                    mapper.error(
                                        SourceDiagnosticCode::invalid_value,
                                        traversal_path + ".crossings[" +
                                            std::to_string(index) + "]",
                                        "expected a terrain this vocabulary "
                                        "names"
                                    );
                                    continue;
                                }
                                result.crossings = static_cast<std::uint8_t>(
                                    result.crossings | bit
                                );
                            }
                        }
                    }
                }
                return result;
            }
        );
    mapper.result.source.weapons =
        mapper.definitions<Weapon>(
            *root, "weapons", true,
            [&mapper](const Object& value, const std::string& path) {
                Weapon result;
                result.id = mapper.id(value, "weapons", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                // Optional, as the schema and `SOURCE_FORMAT.md` both have it:
                // a weapon that names no type is legacy unclassified content
                // with unknown compatibility, not a malformed weapon.
                result.type_id =
                    mapper.reference(value, "weaponTypeId", path, false);
                const auto power = mapper.integer(
                    value, "power", path, 0, damage_stat_maximum, true,
                    damage_stat_reason
                );
                if (power) result.power = static_cast<std::int16_t>(*power);
                // An explicit band wins. `range` alone is the legacy spelling
                // and means one to range, so an author who never asked for a
                // minimum does not get one.
                const bool has_band =
                    mapper.member(value, "minimumRange", path, false) != nullptr ||
                    mapper.member(value, "maximumRange", path, false) != nullptr;
                if (has_band) {
                    const auto minimum = mapper.integer(
                        value, "minimumRange", path, 1,
                        std::numeric_limits<std::uint8_t>::max()
                    );
                    const auto maximum = mapper.integer(
                        value, "maximumRange", path, 1,
                        std::numeric_limits<std::uint8_t>::max()
                    );
                    result.minimum_range =
                        minimum ? static_cast<std::uint8_t>(*minimum) : 1U;
                    result.maximum_range =
                        maximum ? static_cast<std::uint8_t>(*maximum)
                                : result.minimum_range;
                    if (result.minimum_range > result.maximum_range) {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".minimumRange",
                            "minimum range cannot exceed maximum range"
                        );
                    }
                } else {
                    const auto range = mapper.integer(
                        value, "range", path, 1,
                        std::numeric_limits<std::uint8_t>::max()
                    );
                    if (range) {
                        result.minimum_range = 1U;
                        result.maximum_range =
                            static_cast<std::uint8_t>(*range);
                    }
                }
                // How often it lands. Absent means certain, which is what
                // every weapon authored before attacks could miss was.
                if (mapper.member(value, "accuracy", path, false) != nullptr) {
                    const auto accuracy =
                        mapper.integer(value, "accuracy", path, 0, 100);
                    if (accuracy) {
                        result.accuracy =
                            static_cast<std::uint8_t>(*accuracy);
                    }
                }
                return result;
            }
        );
    mapper.result.source.items =
        mapper.definitions<Item>(
            *root, "items", true,
            [&mapper](const Object& value, const std::string& path) {
                Item result;
                result.id = mapper.id(value, "items", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                // Optional, on the weapon type's exact terms.
                result.type_id =
                    mapper.reference(value, "itemTypeId", path, false);
                const auto limit = mapper.integer(
                    value, "stackLimit", path, 1,
                    std::numeric_limits<std::uint16_t>::max()
                );
                if (limit) {
                    result.stack_limit = static_cast<std::uint16_t>(*limit);
                }
                const auto kind = mapper.string(value, "kind", path, false);
                if (kind && *kind == "restore") {
                    result.kind = ItemKind::restore;
                } else if (kind) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".kind",
                        "expected 'restore'"
                    );
                }
                // How much it gives back. Absent means nothing, which is what
                // every item authored before items could be spent gives back.
                if (mapper.member(value, "power", path, false) != nullptr) {
                    const auto power = mapper.integer(
                        value, "power", path, 0, damage_stat_maximum, true,
                        damage_stat_reason
                    );
                    if (power) {
                        result.power = static_cast<std::int16_t>(*power);
                    }
                }
                return result;
            }
        );
    mapper.result.source.unit_types =
        mapper.definitions<UnitType>(
            *root, "unitTypes", true,
            [&mapper](const Object& value, const std::string& path) {
                UnitType result;
                result.id = mapper.id(value, "unitTypes", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                result.class_id = mapper.reference(value, "classId", path);
                result.faction_id = mapper.reference(
                    value, "factionId", path, false
                );
                result.starting_weapons = mapper.references(
                    value, "startingWeaponIds", path
                );
                result.starting_items = mapper.references(
                    value, "startingItemIds", path
                );
                result.abilities = mapper.references(
                    value, "abilityIds", path
                );
                // The style this one character is drawn in. Absent is not a
                // value: it means "the game's", which is resolved at compile
                // time and never written back here, so a project that says
                // nothing keeps saying nothing.
                const auto unit_style =
                    mapper.string(value, "characterStyleId", path, false);
                if (unit_style) {
                    const auto index = character_style_index(*unit_style);
                    if (index < character_style_count) {
                        result.character_style = index;
                    } else {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".characterStyleId",
                            "not a character style the art library offers"
                        );
                    }
                }
                // And the body it is drawn with, read the same way and absent
                // for the same reason.
                const auto unit_figure =
                    mapper.string(value, "characterFigureId", path, false);
                if (unit_figure) {
                    const auto index = character_figure_index(*unit_figure);
                    if (index < character_figure_count) {
                        result.character_figure = index;
                    } else {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".characterFigureId",
                            "not a figure the art library draws"
                        );
                    }
                }
                const auto unit_archetype =
                    mapper.string(value, "characterArchetypeId", path, false);
                if (unit_archetype) {
                    const auto index = character_archetype_index(*unit_archetype);
                    if (index < archetype_count) {
                        result.character_archetype = index;
                    } else {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".characterArchetypeId",
                            "not a character archetype the art library draws"
                        );
                    }
                }
                // What a battle is worth and what a level costs. Absent means
                // the defaults every unit type authored before growth existed
                // reads as: nothing to defeat, a hundred per level.
                if (mapper.member(value, "experienceAward", path, false) !=
                    nullptr) {
                    const auto award = mapper.integer(
                        value, "experienceAward", path, 0,
                        std::numeric_limits<std::uint16_t>::max()
                    );
                    if (award) {
                        result.experience_award =
                            static_cast<std::uint16_t>(*award);
                    }
                }
                if (mapper.member(value, "experiencePerLevel", path, false) !=
                    nullptr) {
                    const auto per_level = mapper.integer(
                        value, "experiencePerLevel", path, 1,
                        std::numeric_limits<std::uint16_t>::max()
                    );
                    if (per_level) {
                        result.experience_per_level =
                            static_cast<std::uint16_t>(*per_level);
                    }
                }
                result.healing_experience = static_cast<std::uint16_t>(
                    mapper.integer(value, "healingExperience", path, 0,
                        std::numeric_limits<std::uint16_t>::max(), false).value_or(0)
                );
                // What this one leaves behind, and how often. Both absent is a
                // unit type that leaves nothing and rolls nothing; either one
                // alone is refused by the compiler, which is where the two
                // halves can be compared against each other.
                result.drop_item =
                    mapper.reference(value, "dropItemId", path, false);
                result.states_carry_capacity = mapper.member(value, "carryCapacity", path, false) != nullptr;
                if (result.states_carry_capacity) {
                    const auto capacity = mapper.integer(value, "carryCapacity", path, 0, 64);
                    if (capacity) result.carry_capacity = static_cast<std::uint16_t>(*capacity);
                }
                if (mapper.member(value, "dropGold", path, false) != nullptr) {
                    const auto gold = mapper.integer(value, "dropGold", path, 1, 32767);
                    if (gold) result.drop_gold = static_cast<std::uint16_t>(*gold);
                }
                result.drop_weapon_id = mapper.reference(value, "dropWeaponId", path, false);
                const bool has_weapon = mapper.member(value, "dropWeaponId", path, false) != nullptr;
                const bool has_weapon_chance = mapper.member(value, "dropWeaponChance", path, false) != nullptr;
                if (has_weapon_chance) {
                    const auto chance = mapper.integer(value, "dropWeaponChance", path, 1, 100);
                    if (chance) result.drop_weapon_chance = static_cast<std::uint8_t>(*chance);
                }
                if (has_weapon != has_weapon_chance) {
                    mapper.error(SourceDiagnosticCode::invalid_value, path + ".dropWeaponId",
                        "dropWeaponId and dropWeaponChance must be authored together");
                }
                if (mapper.member(value, "dropChance", path, false) !=
                    nullptr) {
                    const auto chance =
                        mapper.integer(value, "dropChance", path, 1, 100);
                    if (chance) {
                        result.drop_chance =
                            static_cast<std::uint8_t>(*chance);
                    }
                }
                // The growth rates, read in the one order every level-up rolls
                // them in. An absent block, and an absent stat inside a
                // present one, are both zero: never rolled, never grown.
                const Json* growth =
                    mapper.member(value, "growthRates", path, false);
                if (growth != nullptr) {
                    const std::string growth_path = path + ".growthRates";
                    const Object* fields = mapper.object(*growth, growth_path);
                    if (fields != nullptr) {
                        static constexpr std::array<
                            std::string_view, growable_stat_count>
                            growth_fields{
                                "health",     "strength",
                                "defense",    "resistance",
                                "movement",   "actionPoints",
                                "skill",      "luck",
                                "evasion",    "magic"
                            };
                        for (std::size_t index = 0;
                             index < growable_stat_count; ++index) {
                            const std::string_view field = growth_fields[index];
                            if (mapper.member(
                                    *fields, field, growth_path, false
                                ) == nullptr) {
                                continue;
                            }
                            const auto chance = mapper.integer(
                                *fields, field, growth_path, 0, 100
                            );
                            if (chance) {
                                result.growth.chance[index] =
                                    static_cast<std::uint8_t>(*chance);
                            }
                        }
                    }
                }
                if (const auto* authored = mapper.member(value, "startingStats", path, false)) {
                    const auto stats_path = path + ".startingStats";
                    if (const auto* fields = mapper.object(*authored, stats_path)) {
                        if (const auto* varying = mapper.member(*fields, "varyEnemies", stats_path, false)) {
                            if (const auto* flag = std::get_if<bool>(&varying->value)) result.starting_stats.vary_enemies = *flag;
                            else mapper.error(SourceDiagnosticCode::invalid_value, stats_path + ".varyEnemies", "expected a boolean");
                        }
                        for (std::size_t index = 0; index < core::starting_stat_count; ++index) {
                            const auto stat = specific_stat_name(static_cast<SpecificStat>(index));
                            if (const auto* range = mapper.member(*fields, stat, stats_path, false)) {
                                const auto range_path = stats_path + "." + std::string(stat);
                                if (const auto* bounds = mapper.object(*range, range_path)) {
                                    const auto low = mapper.integer(*bounds, "minDelta", range_path,
                                        -core::maximum_starting_offset, core::maximum_starting_offset);
                                    const auto high = mapper.integer(*bounds, "maxDelta", range_path,
                                        -core::maximum_starting_offset, core::maximum_starting_offset);
                                    if (low && high) result.starting_stats.ranges[index] = {
                                        static_cast<std::int16_t>(*low), static_cast<std::int16_t>(*high)};
                                }
                            }
                        }
                    }
                }
                return result;
            }
        );

    mapper.result.source.maps =
        mapper.definitions<Map>(
            *root, "maps", true,
            [&mapper](const Object& value, const std::string& path) {
                Map result;
                result.id = mapper.id(value, "maps", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                // The bounds `map.schema.json` states, held to here as well.
                // The wider `uint16` the field is stored in is not the rule: a
                // board past this size has coordinates a placement's signed
                // sixteen bits cannot express, and the only thing that refused
                // it before was a cast going negative further downstream.
                const auto width = mapper.integer(
                    value, "width", path, 1, maximum_map_side
                );
                const auto height = mapper.integer(
                    value, "height", path, 1, maximum_map_side
                );
                if (width) result.width = static_cast<std::uint16_t>(*width);
                if (height) result.height = static_cast<std::uint16_t>(*height);
                result.terrain = mapper.references(value, "terrain", path);
                result.terrain_kinds = mapper.terrain_kinds(value, "terrain", path);
                const Json* surroundings = mapper.member(
                    value, "surroundings", path, false
                );
                if (surroundings != nullptr) {
                    const std::string surroundings_path =
                        path + ".surroundings";
                    const Object* outside =
                        mapper.object(*surroundings, surroundings_path);
                    if (outside != nullptr) {
                        const auto mode = mapper.string(
                            *outside, "mode", surroundings_path
                        );
                        if (mode && *mode == "solid") {
                            result.surroundings.mode =
                                MapSurroundingMode::solid;
                        } else if (mode &&
                                   (*mode == "automatic" ||
                                    *mode == "continue")) {
                            result.surroundings.mode =
                                MapSurroundingMode::automatic;
                        } else if (mode && *mode == "manual") {
                            result.surroundings.mode =
                                MapSurroundingMode::manual;
                        } else if (mode && *mode == "fill") {
                            result.surroundings.mode =
                                MapSurroundingMode::fill;
                        } else if (mode && *mode == "blend") {
                            result.surroundings.mode =
                                MapSurroundingMode::blend;
                        } else if (mode) {
                            mapper.error(
                                SourceDiagnosticCode::invalid_value,
                                surroundings_path + ".mode",
                                "expected 'continue', 'fill', 'blend', "
                                "'solid', 'automatic', or 'manual'"
                            );
                        }
                        const auto depth = mapper.integer(
                            *outside, "depth", surroundings_path, 1, 8, false
                        );
                        if (depth) {
                            result.surroundings.depth =
                                static_cast<std::uint8_t>(*depth);
                        }
                        if (const auto colour = mapper.string(
                                *outside, "color", surroundings_path, false
                            )) {
                            std::uint32_t rgb = 0;
                            const bool shaped =
                                colour->size() == 7 && (*colour)[0] == '#';
                            const auto parsed = std::from_chars(
                                colour->data() + (shaped ? 1 : 0),
                                colour->data() + colour->size(), rgb, 16
                            );
                            if (!shaped || parsed.ec != std::errc{} ||
                                parsed.ptr != colour->data() + colour->size()) {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    surroundings_path + ".color",
                                    "expected colour in #RRGGBB form"
                                );
                            } else {
                                result.surroundings.colour = rgb;
                                result.surroundings.states_colour = true;
                            }
                        }
                        result.surroundings.terrain = mapper.references(
                            *outside, "terrain", surroundings_path
                        );
                        result.surroundings.terrain_kinds =
                            mapper.terrain_kinds(
                                *outside, "terrain", surroundings_path
                            );
                        if (result.surroundings.mode ==
                                MapSurroundingMode::fill ||
                            result.surroundings.mode ==
                                MapSurroundingMode::blend) {
                            const auto fill_terrain = mapper.string(
                                *outside, "terrainId", surroundings_path
                            );
                            if (fill_terrain) {
                                result.surroundings.fill_terrain =
                                    core::stable_content_id_v1(*fill_terrain);
                                result.surroundings.fill_terrain_kind =
                                    terrain_kind_index(*fill_terrain);
                            }
                        }
                    }
                }
                const Json* visual_visibility = mapper.member(
                    value, "visualVisibility", path, false
                );
                if (visual_visibility != nullptr) {
                    const std::string visibility_path =
                        path + ".visualVisibility";
                    const Object* visibility =
                        mapper.object(*visual_visibility, visibility_path);
                    if (visibility != nullptr) {
                        const auto radius = mapper.integer(
                            *visibility, "revealRadius", visibility_path,
                            0, 8
                        );
                        if (radius) {
                            result.visual_visibility.reveal_radius =
                                static_cast<std::uint8_t>(*radius);
                        }
                        const Array* cells = mapper.array(
                            *visibility, "hiddenCells", visibility_path
                        );
                        if (cells != nullptr) {
                            if (cells->empty()) {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    visibility_path + ".hiddenCells",
                                    "at least one covered cell is required"
                                );
                            }
                            std::set<std::uint32_t> seen;
                            for (std::size_t index = 0;
                                 index < cells->size(); ++index) {
                                const std::string cell_path =
                                    visibility_path + ".hiddenCells[" +
                                    std::to_string(index) + "]";
                                const Object* cell =
                                    mapper.object((*cells)[index], cell_path);
                                if (cell == nullptr) continue;
                                const auto x = mapper.integer(
                                    *cell, "x", cell_path, 0,
                                    maximum_map_side - 1
                                );
                                const auto y = mapper.integer(
                                    *cell, "y", cell_path, 0,
                                    maximum_map_side - 1
                                );
                                if (!x || !y) continue;
                                if (*x >= result.width ||
                                    *y >= result.height) {
                                    mapper.error(
                                        SourceDiagnosticCode::invalid_value,
                                        cell_path,
                                        "covered cell is outside this map"
                                    );
                                    continue;
                                }
                                const auto cell_index =
                                    static_cast<std::uint32_t>(
                                        *y * result.width + *x
                                    );
                                if (!seen.insert(cell_index).second) {
                                    mapper.error(
                                        SourceDiagnosticCode::invalid_value,
                                        cell_path,
                                        "covered cell is listed twice"
                                    );
                                    continue;
                                }
                                result.visual_visibility.hidden_cells.push_back(
                                    cell_index
                                );
                            }
                        }
                    }
                }
                return result;
            }
        );
    mapper.result.source.factions =
        mapper.definitions<Faction>(
            *root, "factions", false,
            [&mapper](const Object& value, const std::string& path) {
                Faction result;
                result.id = mapper.id(value, "factions", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                const auto colour = mapper.string(value, "color", path, false);
                if (colour) {
                    result.colour = faction_colour_index(*colour);
                    if (result.colour == faction_colour_unchosen) {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".color",
                            "not a colour the art library offers"
                        );
                    }
                }
                return result;
            }
        );
    mapper.result.source.objectives =
        mapper.definitions<Objective>(
            *root, "objectives", false,
            [&mapper](const Object& value, const std::string& path) {
                Objective result;
                result.id = mapper.id(value, "objectives", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                const auto kind = mapper.string(value, "kind", path, false);
                if (!kind || *kind == "defeatAllOpponents") {
                    result.kind = ObjectiveKind::defeat_all_opponents;
                } else if (*kind == "defeatTarget") {
                    result.kind = ObjectiveKind::defeat_target;
                } else if (*kind == "protectTarget") {
                    result.kind = ObjectiveKind::protect_target;
                } else if (*kind == "surviveRounds") {
                    result.kind = ObjectiveKind::survive_rounds;
                } else if (*kind == "reachTiles") {
                    result.kind = ObjectiveKind::reach_tiles;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".kind",
                        "expected 'defeatAllOpponents', 'defeatTarget', "
                        "'protectTarget', 'surviveRounds', or 'reachTiles'"
                    );
                }
                const auto side = mapper.string(value, "side", path, false);
                result.side = side && *side == "second"
                                  ? ObjectiveSide::second
                                  : ObjectiveSide::first;
                if (side && *side != "first" && *side != "second") {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".side",
                        "expected 'first' or 'second'"
                    );
                }
                const bool needs_target =
                    result.kind == ObjectiveKind::defeat_target ||
                    result.kind == ObjectiveKind::protect_target ||
                    result.kind == ObjectiveKind::reach_tiles;
                const auto target =
                    mapper.string(value, "targetPlacementId", path, false);
                if (needs_target && !target) {
                    mapper.error(
                        SourceDiagnosticCode::missing_value,
                        path + ".targetPlacementId",
                        "this objective needs a target placement"
                    );
                }
                // Placements are not a top-level registry, so this is hashed
                // directly rather than resolved through mapper.reference. The
                // encounter section carries the same value per placement.
                if (target) {
                    result.target_placement_id =
                        core::stable_content_id_v1(*target);
                }
                // The count and the kind are one authored fact, so a survive
                // objective with no count and a count on a kind that could
                // never read one are both said out loud rather than silently
                // defaulted or dropped.
                const bool counts =
                    result.kind == ObjectiveKind::survive_rounds;
                const auto rounds =
                    mapper.integer(value, "rounds", path, 1, 65535, false);
                if (counts && !rounds) {
                    mapper.error(
                        SourceDiagnosticCode::missing_value,
                        path + ".rounds",
                        "surviveRounds needs the number of rounds to survive"
                    );
                } else if (!counts && rounds) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".rounds",
                        "only surviveRounds reads a round count"
                    );
                }
                if (counts && rounds) {
                    result.rounds = static_cast<std::uint16_t>(*rounds);
                }
                const Array* exits = mapper.array(value, "exitTiles", path, false);
                const bool reaches = result.kind == ObjectiveKind::reach_tiles;
                if ((reaches && (exits == nullptr || exits->empty() || exits->size() > 16U)) ||
                    (!reaches && exits != nullptr)) {
                    mapper.error(SourceDiagnosticCode::invalid_value, path + ".exitTiles",
                        "reachTiles needs between one and sixteen exits; other goals omit them");
                } else if (exits != nullptr) {
                    for (std::size_t index = 0; index < exits->size(); ++index) {
                        const auto cell_path = path + ".exitTiles[" + std::to_string(index) + "]";
                        const Object* cell = mapper.object((*exits)[index], cell_path);
                        if (cell == nullptr) continue;
                        const auto x = mapper.integer(*cell, "x", cell_path, 0, 4095);
                        const auto y = mapper.integer(*cell, "y", cell_path, 0, 4095);
                        if (x && y) result.exit_tiles.push_back({static_cast<std::uint16_t>(*x), static_cast<std::uint16_t>(*y)});
                    }
                }
                return result;
            }
        );

    mapper.result.source.abilities =
        mapper.definitions<Ability>(
            *root, "abilities", false,
            [&mapper](const Object& value, const std::string& path) {
                Ability result;
                result.id = mapper.id(value, "abilities", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                const auto kind = mapper.string(value, "kind", path);
                if (kind && *kind == "restore") {
                    result.kind = AbilityKind::restore;
                } else if (kind && *kind == "damage") {
                    result.kind = AbilityKind::damage;
                } else if (kind) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".kind",
                        "expected 'damage' or 'restore'"
                    );
                }
                // Refused rather than replaced, for the reason the turn order
                // and the loss rule are: a misspelling quietly read as
                // physical changes what the cast is reduced by and what stat
                // it reads, and the author would never learn that their
                // fireball had stopped being magic.
                const auto damage_type =
                    mapper.string(value, "damageType", path, false);
                if (!damage_type || *damage_type == "physical") {
                    result.damage_type = DamageType::physical;
                } else if (*damage_type == "magical") {
                    result.damage_type = DamageType::magical;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".damageType",
                        "expected 'physical' or 'magical'"
                    );
                }
                const auto area =
                    mapper.string(value, "areaShape", path, false);
                if (!area || *area == "single") {
                    result.area = AreaShape::single;
                } else if (*area == "cross") {
                    result.area = AreaShape::cross;
                } else if (*area == "diamond") {
                    result.area = AreaShape::diamond;
                } else {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".areaShape",
                        "expected 'single', 'cross', or 'diamond'"
                    );
                }
                const auto power = mapper.integer(
                    value, "power", path, 0, damage_stat_maximum, true,
                    damage_stat_reason
                );
                if (power) result.power = static_cast<std::int16_t>(*power);
                const auto minimum = mapper.integer(
                    value, "minimumRange", path, 1,
                    std::numeric_limits<std::uint8_t>::max()
                );
                const auto maximum = mapper.integer(
                    value, "maximumRange", path, 1,
                    std::numeric_limits<std::uint8_t>::max()
                );
                if (minimum) {
                    result.minimum_range = static_cast<std::uint8_t>(*minimum);
                }
                if (maximum) {
                    result.maximum_range = static_cast<std::uint8_t>(*maximum);
                }
                if (minimum && maximum && *minimum > *maximum) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".minimumRange",
                        "minimum range cannot exceed maximum range"
                    );
                }
                if (mapper.member(value, "radius", path, false) != nullptr) {
                    const auto radius = mapper.integer(
                        value, "radius", path, 0,
                        std::numeric_limits<std::uint8_t>::max()
                    );
                    if (radius) {
                        result.radius = static_cast<std::uint8_t>(*radius);
                    }
                }
                // How often the cast lands. Absent means certain, as it does
                // on a weapon.
                if (mapper.member(value, "accuracy", path, false) != nullptr) {
                    const auto accuracy =
                        mapper.integer(value, "accuracy", path, 0, 100);
                    if (accuracy) {
                        result.accuracy =
                            static_cast<std::uint8_t>(*accuracy);
                    }
                }
                return result;
            }
        );
    mapper.result.source.dialogues =
        mapper.definitions<Dialogue>(
            *root, "dialogues", false,
            [&mapper](const Object& value, const std::string& path) {
                Dialogue result;
                result.id = mapper.id(value, "dialogues", path);
                const auto name = mapper.string(value, "name", path);
                if (name) result.name = *name;
                // What the scene is drawn against, held as the menu index plus
                // one so that zero stays "names none". Refused by name here as
                // well as by the schema, for the reason a theme and a style
                // are: a package built by a tool that skipped the schema must
                // not reach a client holding a backdrop nothing can draw.
                const auto backdrop =
                    mapper.string(value, "backgroundId", path, false);
                if (backdrop) {
                    const auto index = backdrop_index(*backdrop);
                    if (index < backdrop_count) {
                        result.backdrop = static_cast<std::uint8_t>(index + 1);
                    } else {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".backgroundId",
                            "not a backdrop the art library offers"
                        );
                    }
                }
                // Who each speaker is. Read before the lines because the lines
                // are joined to it below, and refused a second entry for one
                // speaker here: two answers to "who is Mirea" is a question
                // this reader must not settle by picking one.
                const Array* cast = mapper.array(value, "cast", path, false);
                // Where each kept entry was authored. A refused entry leaves a
                // hole, so a diagnostic reported after the lines are read must
                // name the position an author can find rather than the
                // position the survivor ended up at.
                std::vector<std::size_t> cast_authored_at;
                if (cast != nullptr) {
                    // A cast is capped so that a line can name its speaker in
                    // one byte, which is what keeps the join off every client.
                    //
                    // Asked of the authored array before a single entry is
                    // read, rather than of the surviving list afterwards. The
                    // answer is the same either way; what differs is the work
                    // spent reaching it. Sixty thousand entries took seventy
                    // seconds to be told they were fifty-nine thousand too
                    // many, because every one of them was read, allocated and
                    // compared against every entry before it. On a cartridge
                    // that is a hang rather than a refusal.
                    const std::size_t authored = cast->size();
                    const std::size_t kept =
                        authored > maximum_cast ? maximum_cast : authored;
                    if (authored > maximum_cast) {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            path + ".cast",
                            "a scene may cast at most 255 speakers"
                        );
                    }
                    for (std::size_t index = 0; index < kept; ++index) {
                        const std::string cast_path =
                            path + ".cast[" + std::to_string(index) + "]";
                        const Object* entry =
                            mapper.object((*cast)[index], cast_path);
                        if (entry == nullptr) continue;
                        DialogueCastEntry output;
                        const auto speaker =
                            mapper.string(*entry, "speaker", cast_path);
                        output.unit_type_id =
                            mapper.reference(*entry, "unitTypeId", cast_path);
                        if (!speaker) continue;
                        output.speaker = *speaker;
                        const bool repeated = std::any_of(
                            result.cast.begin(), result.cast.end(),
                            [&output](const DialogueCastEntry& seen) {
                                return seen.speaker == output.speaker;
                            }
                        );
                        if (repeated) {
                            mapper.error(
                                SourceDiagnosticCode::invalid_value,
                                cast_path + ".speaker",
                                "'" + output.speaker +
                                    "' is cast twice in this scene"
                            );
                            continue;
                        }
                        result.cast.push_back(std::move(output));
                        cast_authored_at.push_back(index);
                    }
                }
                // A scene may author no lines at all, which the schema allows
                // and which changes nothing about the cast: an entry nobody
                // speaks for is still an entry nobody speaks for. The
                // reconciliation below therefore runs whether or not there are
                // lines to reconcile against, because the presence of one key
                // must not decide whether a documented refusal exists.
                const Array* lines =
                    mapper.array(value, "lines", path, false);
                for (std::size_t index = 0;
                     lines != nullptr && index < lines->size(); ++index) {
                    const std::string line_path =
                        path + ".lines[" + std::to_string(index) + "]";
                    const Object* line =
                        mapper.object((*lines)[index], line_path);
                    if (line == nullptr) continue;
                    DialogueLine output;
                    const auto speaker =
                        mapper.string(*line, "speaker", line_path);
                    const auto text = mapper.string(*line, "text", line_path);
                    if (speaker) output.speaker = *speaker;
                    if (text) output.text = *text;
                    // The join, done once and here. A line whose speaker no
                    // entry names keeps `cast_entry` at zero, which is what
                    // every line carried before a scene could name anybody.
                    for (std::size_t entry = 0; entry < result.cast.size();
                         ++entry) {
                        if (result.cast[entry].speaker == output.speaker) {
                            output.cast_entry =
                                static_cast<std::uint8_t>(entry + 1);
                            break;
                        }
                    }
                    result.lines.push_back(std::move(output));
                }
                // A cast entry that speaks no line is a mistake worth naming:
                // it is what a renamed speaker leaves behind, and its symptom
                // on screen is the old drawing rather than an error.
                for (std::size_t entry = 0; entry < result.cast.size();
                     ++entry) {
                    const bool spoken = std::any_of(
                        result.lines.begin(), result.lines.end(),
                        [entry](const DialogueLine& line) {
                            return line.cast_entry == entry + 1;
                        }
                    );
                    if (spoken) continue;
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        path + ".cast[" +
                            std::to_string(cast_authored_at[entry]) +
                            "].speaker",
                        "'" + result.cast[entry].speaker +
                            "' speaks no line in this scene"
                    );
                }
                return result;
            }
        );

    const Array* campaigns = mapper.array(*root, "campaigns", "$", false);
    if (campaigns != nullptr) {
        for (std::size_t campaign_index = 0;
             campaign_index < campaigns->size(); ++campaign_index) {
            const std::string campaign_path =
                "$.campaigns[" + std::to_string(campaign_index) + "]";
            const Object* value =
                mapper.object((*campaigns)[campaign_index], campaign_path);
            if (value == nullptr) continue;
            Campaign campaign;
            const auto campaign_key =
                mapper.string(*value, "id", campaign_path);
            campaign.id = mapper.id(*value, "campaigns", campaign_path);
            const auto campaign_name =
                mapper.string(*value, "name", campaign_path);
            if (campaign_name) campaign.name = *campaign_name;
            const auto inventory_mode = mapper.string(*value, "inventoryMode", campaign_path, false);
            if (inventory_mode) {
                if (*inventory_mode == "carried") campaign.inventory_mode = InventoryMode::carried;
                else mapper.error(SourceDiagnosticCode::invalid_value, campaign_path + ".inventoryMode",
                    "expected carried; omit inventoryMode for legacy behavior");
            }
            const auto player_mode =
                mapper.string(*value, "playerMode", campaign_path, false);
            if (!player_mode || *player_mode == "one") {
                campaign.player_mode = LocalPlayerMode::one;
            } else if (*player_mode == "two") {
                campaign.player_mode = LocalPlayerMode::two;
            } else if (*player_mode == "choice") {
                campaign.player_mode = LocalPlayerMode::choice;
            } else {
                mapper.error(
                    SourceDiagnosticCode::invalid_value,
                    campaign_path + ".playerMode",
                    "expected 'one', 'two', or 'choice'"
                );
            }
            // The company, before the flow, because the flow's placements
            // field it and its recruits are appended to it in flow order. The
            // order this vector ends up in is the order persistent identities
            // are assigned in, so it is authored rather than incidental.
            const Array* roster =
                mapper.array(*value, "roster", campaign_path, false);
            if (roster != nullptr) {
                for (std::size_t member_index = 0;
                     member_index < roster->size(); ++member_index) {
                    const std::string member_path = campaign_path + ".roster[" +
                        std::to_string(member_index) + "]";
                    campaign.roster.push_back(
                        read_member(mapper, (*roster)[member_index], member_path, 0)
                    );
                }
            }
            // What the store is founded with, read here for the same reason
            // the company is: what a campaign begins with is decided before
            // any node of it is walked, and a grant carries a join node of
            // zero to say so.
            const Array* starting_store =
                mapper.array(*value, "startingStore", campaign_path, false);
            if (starting_store != nullptr) {
                for (std::size_t stock_index = 0;
                     stock_index < starting_store->size(); ++stock_index) {
                    const std::string stock_path = campaign_path +
                        ".startingStore[" + std::to_string(stock_index) + "]";
                    campaign.grants.push_back(read_grant(
                        mapper, (*starting_store)[stock_index], stock_path, 0
                    ));
                }
            }
            // The flow is optional to the schema, because a campaign may be
            // authored as a portable membership registry rather than as
            // something to play. It is not optional to this compiler: a
            // campaign record holding no node has no node to enter, and
            // `campaign::load_campaign` refuses one outright. Said here in
            // those words rather than reported as a missing required value the
            // schema does not require, and rather than emitted as a record
            // every runtime will decline.
            const Json* flow_json =
                mapper.member(*value, "flow", campaign_path, false);
            if (flow_json == nullptr) {
                mapper.error(
                    SourceDiagnosticCode::unsupported_content,
                    campaign_path + ".flow",
                    "a campaign with no flow has no node to enter, and no "
                    "runtime can walk one"
                );
                mapper.result.source.campaigns.push_back(std::move(campaign));
                continue;
            }
            const Object* flow =
                mapper.object(*flow_json, campaign_path + ".flow");
            if (flow == nullptr) continue;
            // The contract the flow was written against. The schema states it
            // as a constant and requires it; read here as well, on the same
            // terms `schemaVersion` is, because a flow written against a later
            // contract would otherwise be compiled against this one's rules
            // without a word being said about it.
            const auto contract = mapper.string(
                *flow, "contractVersion", campaign_path + ".flow"
            );
            if (contract && *contract != "1.0.0") {
                mapper.error(
                    SourceDiagnosticCode::invalid_value,
                    campaign_path + ".flow.contractVersion",
                    "native compiler supports exactly campaign flow contract "
                    "1.0.0"
                );
            }
            campaign.entry_node_id = mapper.reference(
                *flow, "entryNodeId", campaign_path + ".flow"
            );
            const Array* nodes =
                mapper.array(*flow, "nodes", campaign_path + ".flow");
            if (nodes == nullptr) continue;
            for (std::size_t node_index = 0;
                 node_index < nodes->size(); ++node_index) {
                const std::string node_path = campaign_path + ".flow.nodes[" +
                    std::to_string(node_index) + "]";
                const Object* node =
                    mapper.object((*nodes)[node_index], node_path);
                if (node == nullptr) continue;
                CampaignNode output_node;
                const auto node_key = mapper.string(*node, "id", node_path);
                if (node_key) {
                    output_node.id = core::stable_content_id_v1(*node_key);
                }
                const auto kind = mapper.string(*node, "kind", node_path);
                if (kind && *kind == "encounter") {
                    output_node.kind = CampaignNodeKind::encounter;
                    const std::string encounter_key =
                        campaign_key.value_or("") + "/" +
                        node_key.value_or("");
                    output_node.encounter_id =
                        core::stable_content_id_v1(encounter_key);
                    Encounter encounter;
                    encounter.inventory_mode = campaign.inventory_mode;
                    encounter.id = output_node.encounter_id;
                    encounter.enemy_levels.level = static_cast<std::uint8_t>(
                        mapper.integer(*node, "enemyLevel", node_path, 1, core::maximum_unit_level, false).value_or(0)
                    );
                    encounter.enemy_levels.two_player_level = static_cast<std::uint8_t>(
                        mapper.integer(*node, "enemyLevel2P", node_path, 1, core::maximum_unit_level, false).value_or(0)
                    );
                    const auto name = mapper.string(*node, "name", node_path);
                    if (name) encounter.name = *name;
                    encounter.map_id =
                        mapper.reference(*node, "mapId", node_path);
                    if (const auto* merchant = mapper.member(*node, "battleMerchant", node_path, false)) {
                        read_battle_merchant(mapper, *merchant, node_path + ".battleMerchant", encounter);
                    }
                    encounter.allied_sight_radius = static_cast<std::uint8_t>(
                        mapper.integer(*node, "alliedSightRadius", node_path, 1, 255, false).value_or(0)
                    );
                    encounter.objective_ids = mapper.references(
                        *node, "objectiveIds", node_path
                    );
                    if (const auto* hidden = mapper.array(*node, "hiddenItems", node_path, false)) {
                        if (hidden->size() > core::maximum_hidden_items) {
                            mapper.error(SourceDiagnosticCode::invalid_value, node_path + ".hiddenItems",
                                         "a battle can hide up to 64 items");
                        }
                        for (std::size_t index = 0; index < hidden->size() && index < core::maximum_hidden_items; ++index) {
                            const auto path = node_path + ".hiddenItems[" + std::to_string(index) + "]";
                            const auto* item = mapper.object((*hidden)[index], path);
                            if (item == nullptr) continue;
                            const bool item_named = item->find("itemId") != item->end();
                            const bool weapon_named = item->find("weaponId") != item->end();
                            if (item_named == weapon_named) {
                                mapper.error(SourceDiagnosticCode::invalid_value, path,
                                             "choose an item or a weapon");
                                continue;
                            }
                            core::HiddenItem discovery;
                            discovery.flag = mapper.reference(*item, "flagId", path);
                            discovery.item = mapper.reference(*item, weapon_named ? "weaponId" : "itemId", path);
                            discovery.x = static_cast<std::int16_t>(mapper.integer(*item, "x", path, 0, maximum_map_side - 1).value_or(-1));
                            discovery.y = static_cast<std::int16_t>(mapper.integer(*item, "y", path, 0, maximum_map_side - 1).value_or(-1));
                            discovery.weapon = weapon_named;
                            if (const auto* hint = mapper.member(*item, "glint", path, false)) {
                                if (const auto* glint = std::get_if<bool>(&hint->value)) discovery.glint = *glint;
                                else mapper.error(SourceDiagnosticCode::invalid_value, path + ".glint", "expected a boolean");
                            }
                            encounter.hidden_items.push_back(discovery);
                        }
                    }
                    // A board that states nothing takes the game's default,
                    // which is alternating when the project states none. That
                    // is what a board stating nothing has always meant.
                    const auto order =
                        mapper.string(*node, "turnOrder", node_path, false);
                    if (!order) {
                        encounter.turn_order = default_turn_order;
                    } else if (*order == "alternating") {
                        encounter.turn_order = TurnOrder::alternating;
                    } else if (*order == "sideBlocks") {
                        encounter.turn_order = TurnOrder::side_blocks;
                    } else if (*order == "initiative") {
                        encounter.turn_order = TurnOrder::initiative;
                    } else {
                        mapper.error(
                            SourceDiagnosticCode::invalid_value,
                            node_path + ".turnOrder",
                            "expected 'alternating', 'sideBlocks', or "
                            "'initiative'"
                        );
                    }
                    const Array* placements = mapper.array(
                        *node, "placements", node_path
                    );
                    if (placements != nullptr) {
                        for (std::size_t placement_index = 0;
                             placement_index < placements->size();
                             ++placement_index) {
                            const std::string placement_path =
                                node_path + ".placements[" +
                                std::to_string(placement_index) + "]";
                            const Object* placement = mapper.object(
                                (*placements)[placement_index], placement_path
                            );
                            if (placement == nullptr) continue;
                            Placement output_placement;
                            const auto placement_key = mapper.string(
                                *placement, "id", placement_path
                            );
                            if (placement_key) {
                                output_placement.id =
                                    core::stable_content_id_v1(
                                        encounter_key + "/" + *placement_key
                                    );
                                output_placement.source_key_id =
                                    core::stable_content_id_v1(*placement_key);
                            }
                            // Who stands here. The key a campaign joins its
                            // roster by is the member's, so a placement that
                            // fields one carries the member's identity as its
                            // source key: the same character across every
                            // board that places them, however each board
                            // names the tile.
                            output_placement.member_id = mapper.reference(
                                *placement, "memberId", placement_path, false
                            );
                            if (output_placement.member_id != 0) {
                                output_placement.source_key_id =
                                    output_placement.member_id;
                            }
                            if (const auto* field = mapper.member(
                                    *placement, "battleOnly", placement_path, false
                                )) {
                                const auto* flag = std::get_if<bool>(&field->value);
                                if (flag == nullptr || !*flag) {
                                    mapper.error(SourceDiagnosticCode::invalid_value,
                                        placement_path + ".battleOnly",
                                        "expected true for a battle-only ally");
                                } else {
                                    output_placement.battle_only = true;
                                }
                            }
                            output_placement.unit_type_id = mapper.reference(
                                *placement, "unitTypeId", placement_path
                            );
                            // What the author calls this character. Optional,
                            // and absent is not a gap: a placement with no name
                            // is named after its unit type, with an ordinal
                            // when the board fields more than one of that kind.
                            if (const auto placement_name = mapper.string(
                                    *placement, "name", placement_path, false
                                )) {
                                output_placement.name = *placement_name;
                            }
                            const auto side = mapper.string(
                                *placement, "side", placement_path
                            );
                            if (side && *side == "first") {
                                output_placement.side = EncounterSide::first;
                            } else if (side && *side == "second") {
                                output_placement.side = EncounterSide::second;
                            } else if (side) {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    placement_path + ".side",
                                    "expected 'first' or 'second'"
                                );
                            }
                            output_placement.enemy_levels.level = static_cast<std::uint8_t>(
                                mapper.integer(*placement, "level", placement_path, 1, core::maximum_unit_level, false).value_or(0)
                            );
                            output_placement.enemy_levels.two_player_level = static_cast<std::uint8_t>(
                                mapper.integer(*placement, "level2P", placement_path, 1, core::maximum_unit_level, false).value_or(0)
                            );
                            if (output_placement.enemy_levels.specified() &&
                                output_placement.side != EncounterSide::second) {
                                mapper.error(SourceDiagnosticCode::invalid_value,
                                    placement_path + ".side", "only enemies can set a placement level");
                            }
                            const auto behavior = mapper.string(
                                *placement, "behavior", placement_path, false
                            );
                            if (!behavior || *behavior == "hold") {
                                output_placement.behavior = UnitBehavior::hold;
                            } else if (*behavior == "patrol") {
                                output_placement.behavior = UnitBehavior::patrol;
                            } else if (*behavior == "pursue") {
                                output_placement.behavior = UnitBehavior::pursue;
                            } else {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    placement_path + ".behavior",
                                    "expected 'hold', 'patrol', or 'pursue'"
                                );
                            }
                            const Array* patrol = mapper.array(
                                *placement, "patrolPoints", placement_path, false
                            );
                            if (patrol != nullptr) {
                                for (std::size_t point_index = 0;
                                     point_index < patrol->size();
                                     ++point_index) {
                                    const std::string point_path =
                                        placement_path + ".patrolPoints[" +
                                        std::to_string(point_index) + "]";
                                    const Object* point = mapper.object(
                                        (*patrol)[point_index], point_path
                                    );
                                    if (point == nullptr) continue;
                                    PatrolPoint output_point;
                                    const auto px = mapper.integer(
                                        *point, "x", point_path,
                                        std::numeric_limits<std::int16_t>::min(),
                                        std::numeric_limits<std::int16_t>::max()
                                    );
                                    const auto py = mapper.integer(
                                        *point, "y", point_path,
                                        std::numeric_limits<std::int16_t>::min(),
                                        std::numeric_limits<std::int16_t>::max()
                                    );
                                    if (px) {
                                        output_point.x =
                                            static_cast<std::int16_t>(*px);
                                    }
                                    if (py) {
                                        output_point.y =
                                            static_cast<std::int16_t>(*py);
                                    }
                                    output_placement.patrol.push_back(
                                        output_point
                                    );
                                }
                            }
                            const auto x = mapper.integer(
                                *placement, "x", placement_path,
                                std::numeric_limits<std::int16_t>::min(),
                                std::numeric_limits<std::int16_t>::max()
                            );
                            const auto y = mapper.integer(
                                *placement, "y", placement_path,
                                std::numeric_limits<std::int16_t>::min(),
                                std::numeric_limits<std::int16_t>::max()
                            );
                            if (x) {
                                output_placement.x =
                                    static_cast<std::int16_t>(*x);
                            }
                            if (y) {
                                output_placement.y =
                                    static_cast<std::int16_t>(*y);
                            }
                            const Json* two_player_position = mapper.member(
                                *placement, "twoPlayerPosition", placement_path,
                                false
                            );
                            if (two_player_position != nullptr) {
                                const Object* position = mapper.object(
                                    *two_player_position,
                                    placement_path + ".twoPlayerPosition"
                                );
                                if (position != nullptr) {
                                    const auto two_x = mapper.integer(
                                        *position, "x",
                                        placement_path + ".twoPlayerPosition",
                                        std::numeric_limits<std::int16_t>::min(),
                                        std::numeric_limits<std::int16_t>::max()
                                    );
                                    const auto two_y = mapper.integer(
                                        *position, "y",
                                        placement_path + ".twoPlayerPosition",
                                        std::numeric_limits<std::int16_t>::min(),
                                        std::numeric_limits<std::int16_t>::max()
                                    );
                                    if (two_x && two_y) {
                                        output_placement.two_player_x =
                                            static_cast<std::int16_t>(*two_x);
                                        output_placement.two_player_y =
                                            static_cast<std::int16_t>(*two_y);
                                        output_placement.states_two_player_position =
                                            true;
                                    }
                                }
                            }
                            const auto minimum_players = mapper.integer(
                                *placement, "minimumPlayers", placement_path,
                                2, 2, false
                            );
                            if (minimum_players) {
                                output_placement.minimum_players =
                                    static_cast<std::uint8_t>(*minimum_players);
                            }
                            const auto local_player = mapper.integer(
                                *placement, "player", placement_path,
                                2, 2, false
                            );
                            if (local_player) {
                                output_placement.local_player =
                                    static_cast<std::uint8_t>(*local_player);
                            }
                            // Who can be talked to on this board, and what talking to
                // them records. An absent `talk` is the overwhelmingly common
                // case and costs nothing: no field is materialised and no
                // section is written.
                const Json* talk =
                    mapper.member(*placement, "talk", placement_path, false);
                if (talk != nullptr) {
                    const Object* talk_object =
                        mapper.object(*talk, placement_path + ".talk");
                    if (talk_object != nullptr) {
                        // Required inside the object: a `talk` that names no
                        // flag is an author saying somebody is talkable and
                        // not saying what talking to them does, which nothing
                        // downstream could act on.
                        output_placement.talk_flag_id = mapper.reference(
                            *talk_object, "flagId", placement_path + ".talk"
                        );
                        const auto questions_path = placement_path + ".talk.questions";
                        const auto* questions = mapper.array(
                            *talk_object, "questions", placement_path + ".talk", false
                        );
                        if (questions != nullptr) {
                            auto& conversation = output_placement.conversation;
                            conversation.result_flag = mapper.reference(
                                *talk_object, "replyFlagId", placement_path + ".talk"
                            );
                            const auto key = talk_object->find("replyFlagId");
                            if (key != talk_object->end()) {
                                if (const auto* text = std::get_if<std::string>(&key->second.value)) {
                                    conversation.key = *text;
                                }
                            }
                            for (const auto& value : *questions) {
                                const auto* question = mapper.object(value, questions_path);
                                if (question == nullptr) continue;
                                core::ConversationQuestion parsed;
                                parsed.id = static_cast<std::uint16_t>(
                                    mapper.integer(*question, "id", questions_path, 1, 32767).value_or(0)
                                );
                                parsed.text = mapper.string(*question, "text", questions_path).value_or("");
                                const auto* answers = mapper.array(*question, "answers", questions_path);
                                if (answers == nullptr) continue;
                                for (const auto& answer_value : *answers) {
                                    const auto* answer = mapper.object(answer_value, questions_path + ".answers");
                                    if (answer == nullptr) continue;
                                    parsed.answers.push_back({
                                        mapper.string(*answer, "text", questions_path).value_or(""),
                                        static_cast<std::uint16_t>(mapper.integer(
                                            *answer, "nextQuestionId", questions_path, 1, 32767, false
                                        ).value_or(0)),
                                        static_cast<std::uint16_t>(mapper.integer(
                                            *answer, "id", questions_path, 1, 32767
                                        ).value_or(0)),
                                    });
                                }
                                conversation.questions.push_back(std::move(parsed));
                            }
                            if (!core::valid_map_conversation(conversation) ||
                                conversation.result_flag == output_placement.talk_flag_id) {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value, questions_path,
                                    "write each question and answer, then link every follow-up from an earlier question"
                                );
                            }
                        } else if (talk_object->find("replyFlagId") != talk_object->end()) {
                            mapper.error(SourceDiagnosticCode::missing_value, questions_path, "a reply flag needs questions");
                        }
                    }
                }
                // When this character comes in, if it is not here from the
                // opening. Absent is the overwhelmingly common case and costs
                // nothing: no field is materialised and no section is written.
                //
                // The recurrence is carried as authored rather than expanded
                // here. The simulation expands it, so authoring and packaged
                // content cannot disagree about what
                // "every three rounds, four times" means.
                const Json* arrival = mapper.member(
                    *placement, "arrival", placement_path, false
                );
                if (arrival != nullptr) {
                    const std::string arrival_path = placement_path + ".arrival";
                    const Object* arrival_object =
                        mapper.object(*arrival, arrival_path);
                    if (arrival_object != nullptr) {
                        const auto round = mapper.integer(
                            *arrival_object, "round", arrival_path, 2, 4095
                        );
                        if (round) {
                            output_placement.arrival_round =
                                static_cast<std::uint16_t>(*round);
                        }
                        const auto every = mapper.integer(
                            *arrival_object, "every", arrival_path, 1, 4095,
                            false
                        );
                        const auto times = mapper.integer(
                            *arrival_object, "times", arrival_path, 2, 64,
                            false
                        );
                        // Both halves of the recurrence or neither. A gap with
                        // no number of arrivals is a stream no battle could
                        // outlast; a number with no gap is a stack rather than
                        // a wave.
                        if (every.has_value() != times.has_value()) {
                            mapper.error(
                                SourceDiagnosticCode::invalid_value,
                                arrival_path,
                                "'every' and 'times' are authored together or "
                                "not at all"
                            );
                        } else if (every && times) {
                            output_placement.arrival_every =
                                static_cast<std::uint16_t>(*every);
                            output_placement.arrival_times =
                                static_cast<std::uint16_t>(*times);
                        }
                    }
                }
                encounter.placements.push_back(output_placement);
                        }
                    }
                    if (const auto* areas = mapper.array(*node, "entryAreas", node_path, false)) {
                        for (std::size_t index = 0; index < areas->size(); ++index) {
                            const auto path = node_path + ".entryAreas[" + std::to_string(index) + "]";
                            const auto* value = mapper.object((*areas)[index], path);
                            if (value == nullptr) continue;
                            EntryArea area;
                            const auto id = mapper.string(*value, "id", path);
                            if (id && valid_source_key(*id)) {
                                area.id = core::stable_content_id_v1(*id);
                            } else if (id) {
                                mapper.error(SourceDiagnosticCode::invalid_value, path + ".id", "expected a stable source key");
                            }
                            const auto name = mapper.string(*value, "name", path);
                            if (name && (name->empty() || name->size() > 160U)) {
                                mapper.error(SourceDiagnosticCode::invalid_value, path + ".name", "give the area a name up to 160 bytes");
                            }
                            const auto* tiles = mapper.array(*value, "tiles", path);
                            if (tiles != nullptr) {
                                for (std::size_t tile_index = 0; tile_index < tiles->size(); ++tile_index) {
                                    const auto tile_path = path + ".tiles[" + std::to_string(tile_index) + "]";
                                    const auto* tile = mapper.object((*tiles)[tile_index], tile_path);
                                    if (tile == nullptr) continue;
                                    area.tiles.emplace_back(
                                        mapper.integer(*tile, "x", tile_path, 0, maximum_map_side - 1).value_or(-1),
                                        mapper.integer(*tile, "y", tile_path, 0, maximum_map_side - 1).value_or(-1)
                                    );
                                }
                            }
                            area.dialogue_id = mapper.reference(*value, "dialogueId", path, false);
                            if (const auto* waves = mapper.array(*value, "wavePlacementIds", path, false)) {
                                for (const auto& wave : *waves) {
                                    if (const auto* id = std::get_if<std::string>(&wave.value)) {
                                        area.arrivals.push_back(core::stable_content_id_v1(encounter_key + "/" + *id));
                                    } else {
                                        mapper.error(SourceDiagnosticCode::invalid_value, path + ".wavePlacementIds",
                                                     "choose a placement by id");
                                    }
                                }
                            }
                            encounter.entry_areas.push_back(std::move(area));
                        }
                    }
                    // What is said while this battle is on. Absent is the
                    // overwhelmingly common case and costs nothing: no field
                    // is materialised and no section is written, so a battle
                    // nobody speaks during is the package it always was.
                    {
                        const std::string moments_path = node_path + ".moments";
                        const Array* moments =
                            mapper.array(*node, "moments", node_path, false);
                        if (moments != nullptr) {
                            std::size_t at = 0;
                            for (const Json& entry : *moments) {
                                const std::string moment_path =
                                    moments_path + "[" + std::to_string(at++) + "]";
                                const Object* moment =
                                    mapper.object(entry, moment_path);
                                if (moment == nullptr) continue;
                                Moment output_moment;
                                output_moment.id =
                                    mapper.reference(*moment, "id", moment_path);
                                output_moment.dialogue_id = mapper.reference(
                                    *moment, "dialogueId", moment_path
                                );
                                const auto minimum_players = mapper.integer(
                                    *moment, "minimumPlayers", moment_path,
                                    2, 2, false
                                );
                                if (minimum_players) {
                                    output_moment.minimum_players =
                                        static_cast<std::uint8_t>(
                                            *minimum_players
                                        );
                                }
                                const Json* when = mapper.member(
                                    *moment, "when", moment_path, true
                                );
                                if (when != nullptr) {
                                    const std::string when_path =
                                        moment_path + ".when";
                                    const Object* when_object =
                                        mapper.object(*when, when_path);
                                    if (when_object != nullptr) {
                                        const auto kind = mapper.string(
                                            *when_object, "kind", when_path
                                        );
                                        // The schema's enum has already
                                        // refused anything else; this is the
                                        // join from its word to the byte.
                                        if (kind && *kind == "characterTalked") {
                                            output_moment.trigger =
                                                MomentTrigger::character_talked;
                                        } else if (kind &&
                                                   *kind == "characterFalls") {
                                            output_moment.trigger =
                                                MomentTrigger::character_falls;
                                        } else {
                                            output_moment.trigger =
                                                MomentTrigger::stage_opens;
                                        }
                                        // Named by the author's own placement
                                        // key, hashed the way a placement's own
                                        // identity is hashed, so the two are
                                        // the same number.
                                        const auto about = mapper.string(
                                            *when_object, "placementId",
                                            when_path, false
                                        );
                                        if (about) {
                                            output_moment.placement_id =
                                                core::stable_content_id_v1(
                                                    encounter_key + "/" + *about
                                                );
                                        }
                                    }
                                }
                                encounter.moments.push_back(output_moment);
                            }
                        }
                    }
                    // The region the player arranges their own troops in. An
                    // encounter that says nothing here has no deployment phase
                    // and every character opens on the tile its placement
                    // names, which is what every encounter written before this
                    // says and what keeps such a board byte-identical.
                    const Json* deployment_json = mapper.member(
                        *node, "deployment", node_path, false
                    );
                    if (deployment_json != nullptr) {
                        const std::string zone_path =
                            node_path + ".deployment";
                        const Object* deployment =
                            mapper.object(*deployment_json, zone_path);
                        if (deployment != nullptr) {
                            const auto zone_key =
                                mapper.string(*deployment, "id", zone_path);
                            if (zone_key) {
                                encounter.deployment.id =
                                    core::stable_content_id_v1(*zone_key);
                            }
                            // Optional, because a deployment may state only a
                            // capacity. Which of the two it must state is
                            // decided in the compiler beside every other thing
                            // that can be wrong with a deployment, rather than
                            // here where the answer would be "a missing field".
                            const Array* tiles = mapper.array(
                                *deployment, "tiles", zone_path, false
                            );
                            if (tiles != nullptr) {
                                for (std::size_t tile_index = 0;
                                     tile_index < tiles->size(); ++tile_index) {
                                    const std::string tile_path = zone_path +
                                        ".tiles[" +
                                        std::to_string(tile_index) + "]";
                                    const Object* tile = mapper.object(
                                        (*tiles)[tile_index], tile_path
                                    );
                                    if (tile == nullptr) continue;
                                    PatrolPoint output_tile;
                                    const auto tx = mapper.integer(
                                        *tile, "x", tile_path,
                                        std::numeric_limits<std::int16_t>::min(),
                                        std::numeric_limits<std::int16_t>::max()
                                    );
                                    const auto ty = mapper.integer(
                                        *tile, "y", tile_path,
                                        std::numeric_limits<std::int16_t>::min(),
                                        std::numeric_limits<std::int16_t>::max()
                                    );
                                    if (tx) {
                                        output_tile.x =
                                            static_cast<std::int16_t>(*tx);
                                    }
                                    if (ty) {
                                        output_tile.y =
                                            static_cast<std::int16_t>(*ty);
                                    }
                                    encounter.deployment.tiles.push_back(
                                        output_tile
                                    );
                                }
                            }
                            // How many of the company may take this field.
                            // Absent is no cap, which is what the placements
                            // alone have always meant.
                            const auto capacity = mapper.integer(
                                *deployment, "capacity", zone_path, 1, 4095,
                                false
                            );
                            if (capacity) {
                                encounter.deployment.capacity =
                                    static_cast<std::uint16_t>(*capacity);
                            }
                        }
                    }
                    mapper.result.source.encounters.push_back(
                        std::move(encounter)
                    );
                } else if (kind && *kind == "terminal") {
                    output_node.kind = CampaignNodeKind::terminal;
                } else if (kind && *kind == "story") {
                    output_node.kind = CampaignNodeKind::story;
                } else if (kind) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        node_path + ".kind",
                        "expected 'encounter', 'story', or 'terminal'"
                    );
                }
                if (output_node.kind != CampaignNodeKind::encounter) {
                    for (const char* field : {"enemyLevel", "enemyLevel2P"}) {
                        if (mapper.member(*node, field, node_path, false) != nullptr) {
                            mapper.error(SourceDiagnosticCode::invalid_value,
                                node_path + "." + field, "only battles can set an enemy level");
                        }
                    }
                }
                // A region on a node that is not a battle is a region nobody
                // could ever be arranged in, and saying nothing about it would
                // leave an author looking at a field the compiler silently
                // dropped.
                if (output_node.kind != CampaignNodeKind::encounter &&
                    mapper.member(*node, "deployment", node_path, false) !=
                        nullptr) {
                    mapper.error(
                        SourceDiagnosticCode::invalid_value,
                        node_path + ".deployment",
                        "only an encounter node arranges troops"
                    );
                }
                if (const auto* shop = mapper.member(*node, "shop", node_path, false)) {
                    read_shop(mapper, *shop, node_path + ".shop", output_node, campaign.inventory_mode);
                }
                if (output_node.kind != CampaignNodeKind::encounter &&
                    mapper.member(*node, "battleMerchant", node_path, false) != nullptr) {
                    mapper.error(SourceDiagnosticCode::invalid_value, node_path + ".battleMerchant",
                                 "only an encounter node can host a battle merchant");
                }
                if (output_node.kind != CampaignNodeKind::encounter &&
                    mapper.member(*node, "alliedSightRadius", node_path, false) != nullptr) {
                    mapper.error(SourceDiagnosticCode::invalid_value, node_path + ".alliedSightRadius",
                                 "only an encounter node can limit allied sight");
                }
                output_node.dialogue_ids = mapper.references(
                    *node, "dialogueIds", node_path
                );
                // Who joins when this node completes, appended to the company
                // in flow order behind everyone already in it.
                const Array* recruits =
                    mapper.array(*node, "recruits", node_path, false);
                if (recruits != nullptr) {
                    for (std::size_t recruit_index = 0;
                         recruit_index < recruits->size(); ++recruit_index) {
                        const std::string recruit_path = node_path +
                            ".recruits[" + std::to_string(recruit_index) + "]";
                        campaign.roster.push_back(read_member(
                            mapper, (*recruits)[recruit_index], recruit_path,
                            output_node.id
                        ));
                    }
                }
                // What passing this node puts in the store, appended in flow
                // order behind everything already granted. A grant is an event
                // rather than a statement about how much the store should
                // hold, so a node a route returns to grants again.
                const Array* grants =
                    mapper.array(*node, "grants", node_path, false);
                if (grants != nullptr) {
                    for (std::size_t grant_index = 0;
                         grant_index < grants->size(); ++grant_index) {
                        const std::string grant_path = node_path + ".grants[" +
                            std::to_string(grant_index) + "]";
                        campaign.grants.push_back(read_grant(
                            mapper, (*grants)[grant_index], grant_path,
                            output_node.id
                        ));
                    }
                }
                const Array* transitions = mapper.array(
                    *node, "transitions", node_path
                );
                if (transitions != nullptr) {
                    for (std::size_t transition_index = 0;
                         transition_index < transitions->size();
                         ++transition_index) {
                        const std::string transition_path =
                            node_path + ".transitions[" +
                            std::to_string(transition_index) + "]";
                        const Object* transition = mapper.object(
                            (*transitions)[transition_index], transition_path
                        );
                        if (transition == nullptr) continue;
                        const StableId target = mapper.reference(
                            *transition, "targetNodeId", transition_path
                        );
                        const Json* when = mapper.member(
                            *transition, "when", transition_path, false
                        );
                        if (when == nullptr) {
                            output_node.unconditional_targets.push_back(target);
                            continue;
                        }
                        const Object* condition =
                            mapper.object(*when, transition_path + ".when");
                        if (condition == nullptr) continue;
                        const auto condition_kind = mapper.string(
                            *condition, "kind", transition_path + ".when"
                        );
                        if (!condition_kind) continue;

                        CampaignConditionalTarget branch;
                        branch.target_id = target;
                        const auto priority = mapper.integer(
                            *transition, "priority", transition_path, 0,
                            std::numeric_limits<std::uint16_t>::max()
                        );
                        if (priority) {
                            branch.priority =
                                static_cast<std::uint16_t>(*priority);
                        }

                        // Reads one predicate: an objective's result, an item
                        // count in the shared store, or a world flag's value.
                        const auto read_predicate =
                            [&mapper](
                                const Object& source,
                                const std::string& source_path,
                                CampaignPredicate& predicate
                            ) -> bool {
                            const auto kind =
                                mapper.string(source, "kind", source_path);
                            if (!kind) return false;
                            if (*kind == "worldFlagEquals") {
                                predicate.kind =
                                    CampaignPredicateKind::world_flag_equals;
                                // The flag key is a source key with no record
                                // behind it, hashed exactly as every other
                                // stable identity is. What tells it apart from
                                // an objective of the same name is the category
                                // it is read back under, not the hash.
                                predicate.subject = mapper.reference(
                                    source, "flagId", source_path
                                );
                                if (predicate.subject == 0) return false;
                                const Json* const value = mapper.member(
                                    source, "value", source_path
                                );
                                if (value == nullptr) return false;
                                if (const auto* flag =
                                        std::get_if<bool>(&value->value)) {
                                    predicate.value_type = 1;
                                    predicate.value = *flag ? 1 : 0;
                                    return true;
                                }
                                if (const auto* number =
                                        std::get_if<std::int64_t>(
                                            &value->value
                                        )) {
                                    predicate.value_type = 2;
                                    predicate.value = *number;
                                    return true;
                                }
                                // A string world value is authorable in the
                                // schema and has no typed home in the campaign
                                // state, whose vocabulary is boolean and
                                // integer. Refused by name rather than hashed
                                // into a number nobody authored.
                                mapper.error(
                                    SourceDiagnosticCode::unsupported_content,
                                    source_path + ".value",
                                    "a world flag compares as a boolean or a "
                                    "whole number"
                                );
                                return false;
                            }
                            if (*kind == "inventoryAtLeast") {
                                predicate.kind =
                                    CampaignPredicateKind::inventory_at_least;
                                predicate.subject = mapper.reference(
                                    source, "itemId", source_path
                                );
                                const auto quantity = mapper.integer(
                                    source, "quantity", source_path, 1,
                                    std::numeric_limits<std::uint32_t>::max()
                                );
                                if (predicate.subject == 0 || !quantity) {
                                    return false;
                                }
                                predicate.value = *quantity;
                                return true;
                            }
                            if (*kind != "objectiveResult") {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    source_path + ".kind",
                                    "expected 'objectiveResult', "
                                    "'inventoryAtLeast', or 'worldFlagEquals'"
                                );
                                return false;
                            }
                            predicate.kind =
                                CampaignPredicateKind::objective_result;
                            predicate.subject = mapper.reference(
                                source, "objectiveId", source_path
                            );
                            const auto outcome =
                                mapper.string(source, "result", source_path);
                            if (outcome && *outcome == "defeat") {
                                predicate.result = ObjectiveOutcome::failed;
                            } else if (outcome && *outcome == "victory") {
                                predicate.result = ObjectiveOutcome::satisfied;
                            } else if (outcome) {
                                mapper.error(
                                    SourceDiagnosticCode::invalid_value,
                                    source_path + ".result",
                                    "expected 'victory' or 'defeat'"
                                );
                                return false;
                            }
                            return true;
                        };

                        const std::string when_path = transition_path + ".when";
                        bool usable = true;
                        if (*condition_kind == "objectiveResult" ||
                            *condition_kind == "inventoryAtLeast" ||
                            *condition_kind == "worldFlagEquals") {
                            branch.combinator = ConditionCombinator::all;
                            CampaignPredicate predicate;
                            usable = read_predicate(
                                *condition, when_path, predicate
                            );
                            if (usable) branch.predicates.push_back(predicate);
                        } else if (*condition_kind == "not") {
                            branch.combinator = ConditionCombinator::none;
                            const Json* inner = mapper.member(
                                *condition, "condition", when_path
                            );
                            const Object* nested = inner == nullptr
                                ? nullptr
                                : mapper.object(*inner, when_path + ".condition");
                            CampaignPredicate predicate;
                            usable = nested != nullptr &&
                                read_predicate(
                                    *nested, when_path + ".condition", predicate
                                );
                            if (usable) branch.predicates.push_back(predicate);
                        } else if (*condition_kind == "all" ||
                                   *condition_kind == "any") {
                            branch.combinator = *condition_kind == "all"
                                                    ? ConditionCombinator::all
                                                    : ConditionCombinator::any;
                            const Array* nested = mapper.array(
                                *condition, "conditions", when_path
                            );
                            if (nested == nullptr) {
                                usable = false;
                            } else {
                                for (std::size_t nested_index = 0;
                                     nested_index < nested->size();
                                     ++nested_index) {
                                    const std::string nested_path =
                                        when_path + ".conditions[" +
                                        std::to_string(nested_index) + "]";
                                    const Object* entry = mapper.object(
                                        (*nested)[nested_index], nested_path
                                    );
                                    CampaignPredicate predicate;
                                    if (entry == nullptr ||
                                        !read_predicate(
                                            *entry, nested_path, predicate
                                        )) {
                                        usable = false;
                                        break;
                                    }
                                    branch.predicates.push_back(predicate);
                                }
                                if (branch.predicates.empty()) usable = false;
                            }
                        } else {
                            mapper.error(
                                SourceDiagnosticCode::invalid_value,
                                when_path + ".kind",
                                "expected 'objectiveResult', "
                                "'inventoryAtLeast', 'worldFlagEquals', "
                                "'all', 'any', or 'not'"
                            );
                            usable = false;
                        }
                        if (!usable) continue;
                        output_node.conditional_targets.push_back(branch);
                    }
                }
                campaign.nodes.push_back(std::move(output_node));
            }
            mapper.result.source.campaigns.push_back(std::move(campaign));
        }
    }

    return std::move(mapper.result);
}

SourceTextResult instantiate_source_project_json(
    std::string_view template_json,
    std::string_view package_id,
    std::string_view game_id,
    std::string_view title
) {
    SourceTextResult result;
    Json document;
    try {
        document = JsonParser(template_json).parse();
    } catch (const JsonError& error) {
        result.diagnostics.push_back({
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        });
        return result;
    }
    auto* root = std::get_if<Json::Object>(&document.value);
    if (root == nullptr) {
        result.diagnostics.push_back({
            SourceDiagnosticCode::invalid_value, "$", "expected object"
        });
        return result;
    }
    (*root)["packageId"] = Json{std::string(package_id)};
    (*root)["gameId"] = Json{std::string(game_id)};
    (*root)["title"] = Json{std::string(title)};
    append_json(result.json, document, 0);
    result.json.push_back('\n');

    const SourceParseResult parsed = parse_source_project_json(result.json);
    if (!parsed) {
        result.diagnostics = parsed.diagnostics;
        result.json.clear();
    }
    return result;
}

namespace {

struct EditableMapDocument final {
    Json document;
    Object* map{};
    Array* terrain{};
    std::int64_t width{};
    std::int64_t height{};
    std::size_t index{};
};

bool valid_source_key(std::string_view value) noexcept {
    if (value.empty() || value.size() > 96 || value.front() < 'a' ||
        value.front() > 'z') {
        return false;
    }
    bool after_separator = false;
    for (std::size_t index = 1; index < value.size(); ++index) {
        const char character = value[index];
        const bool alphanumeric =
            (character >= 'a' && character <= 'z') ||
            (character >= '0' && character <= '9');
        const bool separator =
            character == '.' || character == '_' || character == '-';
        if (!alphanumeric && !separator) return false;
        if (separator && (after_separator || index + 1 == value.size())) {
            return false;
        }
        after_separator = separator;
    }
    return true;
}

void refuse_edit(
    SourceTextResult& result,
    SourceDiagnosticCode code,
    std::string path,
    std::string detail
) {
    result.diagnostics.push_back(
        {code, std::move(path), std::move(detail)}
    );
}

bool open_editable_map(
    std::string_view source_json,
    std::string_view map_id,
    EditableMapDocument& editable,
    SourceTextResult& result
) {
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return false;
    }
    try {
        editable.document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return false;
    }

    auto* root = std::get_if<Object>(&editable.document.value);
    if (root == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$", "expected object"
        );
        return false;
    }
    const auto maps_member = root->find("maps");
    auto* maps = maps_member == root->end()
                     ? nullptr
                     : std::get_if<Array>(&maps_member->second.value);
    if (maps == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "expected array"
        );
        return false;
    }

    Object* selected = nullptr;
    for (std::size_t index = 0; index < maps->size(); ++index) {
        auto* map = std::get_if<Object>(&(*maps)[index].value);
        if (map == nullptr) continue;
        const auto id_member = map->find("id");
        if (id_member == map->end()) continue;
        const auto* id = std::get_if<std::string>(&id_member->second.value);
        if (id != nullptr && *id == map_id) {
            selected = map;
            editable.index = index;
            break;
        }
    }
    if (selected == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "map '" + std::string(map_id) + "' was not found"
        );
        return false;
    }

    const std::string path = "$.maps[" + std::to_string(editable.index) + "]";
    const auto width_member = selected->find("width");
    const auto height_member = selected->find("height");
    const auto terrain_member = selected->find("terrain");
    const auto* width = width_member == selected->end()
                            ? nullptr
                            : std::get_if<std::int64_t>(
                                  &width_member->second.value
                              );
    const auto* height = height_member == selected->end()
                             ? nullptr
                             : std::get_if<std::int64_t>(
                                   &height_member->second.value
                               );
    editable.terrain = terrain_member == selected->end()
                           ? nullptr
                           : std::get_if<Array>(&terrain_member->second.value);
    if (width == nullptr || height == nullptr || editable.terrain == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path,
            "map dimensions and terrain must be present"
        );
        return false;
    }
    editable.width = *width;
    editable.height = *height;
    editable.map = selected;
    return true;
}

void finish_document_edit(Json& document, SourceTextResult& result) {
    append_json(result.json, document, 0);
    result.json.push_back('\n');
    const SourceParseResult after = parse_source_project_json(result.json);
    if (!after) {
        result.diagnostics = after.diagnostics;
        result.json.clear();
    }
}

void finish_map_edit(
    EditableMapDocument& editable,
    SourceTextResult& result
) {
    finish_document_edit(editable.document, result);
}

Object* find_object_by_id(
    Array& values,
    std::string_view id,
    std::size_t* found_index = nullptr
) {
    for (std::size_t index = 0; index < values.size(); ++index) {
        auto* value = std::get_if<Object>(&values[index].value);
        if (value == nullptr) continue;
        const auto id_member = value->find("id");
        if (id_member == value->end()) continue;
        const auto* candidate =
            std::get_if<std::string>(&id_member->second.value);
        if (candidate == nullptr || *candidate != id) continue;
        if (found_index != nullptr) *found_index = index;
        return value;
    }
    return nullptr;
}

Array* mutable_array(Object& owner, std::string_view key) {
    const auto found = owner.find(std::string(key));
    return found == owner.end() ? nullptr
                                : std::get_if<Array>(&found->second.value);
}

Object* mutable_object(Object& owner, std::string_view key) {
    const auto found = owner.find(std::string(key));
    return found == owner.end() ? nullptr
                                : std::get_if<Object>(&found->second.value);
}

const Object* object_member(const Object& owner, std::string_view key) {
    const auto found = owner.find(std::string(key));
    return found == owner.end()
               ? nullptr
               : std::get_if<Object>(&found->second.value);
}

const std::string* string_member(
    const Object& owner,
    std::string_view key
) {
    const auto found = owner.find(std::string(key));
    return found == owner.end()
               ? nullptr
               : std::get_if<std::string>(&found->second.value);
}

const std::int64_t* integer_member(
    const Object& owner,
    std::string_view key
) {
    const auto found = owner.find(std::string(key));
    return found == owner.end()
               ? nullptr
               : std::get_if<std::int64_t>(&found->second.value);
}

const Array* array_member(const Object& owner, std::string_view key) {
    const auto found = owner.find(key);
    return found == owner.end() ? nullptr : std::get_if<Array>(&found->second.value);
}

std::string placement_talk_flag(
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id
) {
    const std::string owner = std::string(campaign_id) + "/" +
                              std::string(node_id) + "/" +
                              std::string(placement_id) + "/talk";
    return "talk_" + std::to_string(core::stable_content_id_v1(owner));
}

Array placements_without_talk(const Array& placements) {
    Array result = placements;
    for (Json& value : result) {
        if (auto* placement = std::get_if<Object>(&value.value)) {
            placement->erase("talk");
        }
    }
    return result;
}

void copy_chapter_battle_setup(
    const Object& source, const Array& placements, Object& battle
) {
    battle.emplace("placements", Json{placements_without_talk(placements)});
    for (const std::string_view key : {
             "objectiveIds", "turnOrder", "deployment", "enemyLevel", "enemyLevel2P",
         }) {
        const auto found = source.find(key);
        if (found != source.end()) battle.emplace(std::string(key), found->second);
    }
    const auto* areas = array_member(source, "entryAreas");
    if (areas == nullptr) return;
    // A copied reinforcement still needs its trigger. Its original scene
    // belongs to the previous chapter, just like the placements' Talk lines.
    Array reinforcement_areas;
    for (const Json& value : *areas) {
        const auto* area = std::get_if<Object>(&value.value);
        if (area == nullptr) continue;
        const auto* ids = array_member(*area, "wavePlacementIds");
        if (ids == nullptr || ids->empty()) continue;
        Object copied = *area;
        copied.erase("dialogueId");
        reinforcement_areas.push_back(Json{std::move(copied)});
    }
    if (!reinforcement_areas.empty()) {
        battle.emplace("entryAreas", Json{std::move(reinforcement_areas)});
    }
}

bool reads_world_flag(const Json& value, std::string_view flag_id) {
    if (const auto* object = std::get_if<Object>(&value.value)) {
        const std::string* kind = string_member(*object, "kind");
        const std::string* candidate = string_member(*object, "flagId");
        if (kind != nullptr && *kind == "worldFlagEquals" &&
            candidate != nullptr && *candidate == flag_id) {
            return true;
        }
        return std::any_of(
            object->begin(), object->end(),
            [&](const auto& member) {
                return reads_world_flag(member.second, flag_id);
            }
        );
    }
    if (const auto* array = std::get_if<Array>(&value.value)) {
        return std::any_of(
            array->begin(), array->end(),
            [&](const Json& child) {
                return reads_world_flag(child, flag_id);
            }
        );
    }
    return false;
}

bool reads_dialogue_reference(const Json& value, std::string_view dialogue_id) {
    if (const auto* object = std::get_if<Object>(&value.value)) {
        for (const auto& [key, child] : *object) {
            if (key == "dialogueId") {
                const auto* id = std::get_if<std::string>(&child.value);
                if (id != nullptr && *id == dialogue_id) return true;
            }
            if (key == "dialogueIds") {
                const auto* ids = std::get_if<Array>(&child.value);
                if (ids != nullptr && std::any_of(
                        ids->begin(), ids->end(), [&](const Json& entry) {
                            const auto* id =
                                std::get_if<std::string>(&entry.value);
                            return id != nullptr && *id == dialogue_id;
                        }
                    )) {
                    return true;
                }
            }
            if (reads_dialogue_reference(child, dialogue_id)) return true;
        }
    }
    if (const auto* array = std::get_if<Array>(&value.value)) {
        return std::any_of(
            array->begin(), array->end(), [&](const Json& child) {
                return reads_dialogue_reference(child, dialogue_id);
            }
        );
    }
    return false;
}

struct EditableEncounterDocument final {
    Json document;
    SourceParseResult before;
    Object* root{};
    Object* campaign{};
    Object* node{};
    Object* map{};
    Array* placements{};
    std::int64_t width{};
    std::int64_t height{};
    std::string node_path;
};

bool open_editable_encounter(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    EditableEncounterDocument& editable,
    SourceTextResult& result
) {
    for (const auto& [value, label] : {
             std::pair{campaign_id, "campaign"},
             std::pair{node_id, "node"},
         }) {
        if (!valid_source_key(value)) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.campaigns",
                std::string(label) + " id must be a stable source-key string"
            );
            return false;
        }
    }
    editable.before = parse_source_project_json(source_json);
    if (!editable.before) {
        result.diagnostics = editable.before.diagnostics;
        return false;
    }
    try {
        editable.document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return false;
    }
    editable.root = std::get_if<Object>(&editable.document.value);
    Array* campaigns = editable.root == nullptr
                           ? nullptr
                           : mutable_array(*editable.root, "campaigns");
    if (campaigns == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "expected array"
        );
        return false;
    }

    std::size_t campaign_index = 0;
    editable.campaign =
        find_object_by_id(*campaigns, campaign_id, &campaign_index);
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    if (editable.campaign == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "campaign '" + std::string(campaign_id) + "' was not found"
        );
        return false;
    }
    Object* flow = mutable_object(*editable.campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    if (nodes == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "expected array"
        );
        return false;
    }

    std::size_t node_index = 0;
    editable.node = find_object_by_id(*nodes, node_id, &node_index);
    editable.node_path = campaign_path + ".flow.nodes[" +
                         std::to_string(node_index) + "]";
    if (editable.node == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "node '" + std::string(node_id) + "' was not found"
        );
        return false;
    }
    const std::string* kind = string_member(*editable.node, "kind");
    const std::string* map_id = string_member(*editable.node, "mapId");
    editable.placements = mutable_array(*editable.node, "placements");
    if (kind == nullptr || *kind != "encounter" || map_id == nullptr ||
        editable.placements == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            editable.node_path,
            "expected encounter node with map and placements"
        );
        return false;
    }

    Array* maps = mutable_array(*editable.root, "maps");
    editable.map =
        maps == nullptr ? nullptr : find_object_by_id(*maps, *map_id);
    const std::int64_t* width = editable.map == nullptr
                                    ? nullptr
                                    : integer_member(*editable.map, "width");
    const std::int64_t* height = editable.map == nullptr
                                     ? nullptr
                                     : integer_member(*editable.map, "height");
    if (width == nullptr || height == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            editable.node_path + ".mapId",
            "encounter map was not found"
        );
        return false;
    }
    editable.width = *width;
    editable.height = *height;
    return true;
}

bool placement_destination_is_valid(
    const EditableEncounterDocument& editable,
    std::int64_t x,
    std::int64_t y,
    const Object* moving,
    const std::string& path,
    SourceTextResult& result
) {
    if (x < 0 || y < 0 || x >= editable.width || y >= editable.height) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path,
            "placement destination is outside its map"
        );
        return false;
    }
    std::set<std::string_view> entry_waves;
    if (const auto* areas = array_member(*editable.node, "entryAreas")) {
        for (const Json& value : *areas) {
            const auto* area = std::get_if<Object>(&value.value);
            const auto* ids = area == nullptr ? nullptr : array_member(*area, "wavePlacementIds");
            if (ids == nullptr) continue;
            for (const Json& id : *ids) {
                if (const auto* key = std::get_if<std::string>(&id.value)) {
                    entry_waves.emplace(*key);
                }
            }
        }
    }
    const auto is_later_arrival = [&entry_waves](const Object& placement) {
        const auto* id = string_member(placement, "id");
        return placement.find("arrival") != placement.end() ||
            (id != nullptr && entry_waves.count(*id) != 0U);
    };
    if (moving != nullptr && is_later_arrival(*moving)) return true;

    using Position = std::pair<std::int64_t, std::int64_t>;
    const auto coop_position = [](const Object* placement, Position base) -> Position {
        const auto* position = placement == nullptr
            ? nullptr : object_member(*placement, "twoPlayerPosition");
        if (position != nullptr) {
            const auto* coop_x = integer_member(*position, "x");
            const auto* coop_y = integer_member(*position, "y");
            if (coop_x != nullptr && coop_y != nullptr) return {*coop_x, *coop_y};
        }
        return base;
    };
    const auto appears_in_solo = [](const Object* placement) {
        const auto* minimum = placement == nullptr
            ? nullptr : integer_member(*placement, "minimumPlayers");
        return minimum == nullptr || *minimum == 1;
    };
    const Position solo_destination{x, y};
    const Position coop_destination = coop_position(moving, solo_destination);
    const bool check_solo = appears_in_solo(moving);
    for (const Json& value : *editable.placements) {
        const auto* other = std::get_if<Object>(&value.value);
        if (other == nullptr || other == moving ||
            is_later_arrival(*other)) {
            continue;
        }
        const std::int64_t* other_x = integer_member(*other, "x");
        const std::int64_t* other_y = integer_member(*other, "y");
        if (other_x == nullptr || other_y == nullptr) continue;
        const Position other_base{*other_x, *other_y};
        const bool solo_taken = check_solo && appears_in_solo(other) &&
                                other_base == solo_destination;
        if (solo_taken || coop_position(other, other_base) == coop_destination) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                path,
                "another opening placement already occupies that tile"
            );
            return false;
        }
    }
    return true;
}

void finish_encounter_edit(
    EditableEncounterDocument& editable,
    SourceTextResult& result,
    const std::string& path,
    std::string_view edit_kind = "placement"
) {
    const bool was_playable = static_cast<bool>(compile(editable.before.source));
    finish_document_edit(editable.document, result);
    if (!result || !was_playable) return;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return;
    result.json.clear();
    std::string detail = std::string(edit_kind) +
                         " edit would make this playable project invalid";
    if (after && !compiled.diagnostics.empty()) {
        detail += " (";
        detail += diagnostic_name(compiled.diagnostics.front().code);
        detail += ")";
    }
    refuse_edit(
        result,
        SourceDiagnosticCode::invalid_value,
        path,
        std::move(detail)
    );
}

struct EditableDialogueDocument final {
    Json document;
    SourceParseResult before;
    Object* root{};
    Object* dialogue{};
    Array* lines{};
    std::string path;
};

bool open_editable_dialogue(
    std::string_view source_json,
    std::string_view dialogue_id,
    EditableDialogueDocument& editable,
    SourceTextResult& result
) {
    if (!valid_source_key(dialogue_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue id must be a stable source-key string"
        );
        return false;
    }
    editable.before = parse_source_project_json(source_json);
    if (!editable.before) {
        result.diagnostics = editable.before.diagnostics;
        return false;
    }
    try {
        editable.document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return false;
    }
    editable.root = std::get_if<Object>(&editable.document.value);
    Array* dialogues =
        editable.root == nullptr
            ? nullptr
            : mutable_array(*editable.root, "dialogues");
    if (dialogues == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "expected array"
        );
        return false;
    }
    std::size_t dialogue_index = 0;
    editable.dialogue =
        find_object_by_id(*dialogues, dialogue_id, &dialogue_index);
    editable.path =
        "$.dialogues[" + std::to_string(dialogue_index) + "]";
    if (editable.dialogue == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue '" + std::string(dialogue_id) + "' was not found"
        );
        return false;
    }
    editable.lines = mutable_array(*editable.dialogue, "lines");
    if (editable.lines == nullptr &&
        editable.dialogue->find("lines") == editable.dialogue->end()) {
        auto inserted = editable.dialogue->emplace("lines", Json{Array{}});
        editable.lines = std::get_if<Array>(&inserted.first->second.value);
    }
    if (editable.lines == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines", "expected array"
        );
        return false;
    }
    return true;
}

bool dialogue_line_text_is_valid(
    std::string_view speaker,
    std::string_view line_text,
    const std::string& path,
    SourceTextResult& result
) {
    if (speaker.empty() || speaker.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path + ".speaker",
            "dialogue speaker must contain between 1 and 160 characters"
        );
        return false;
    }
    if (line_text.empty() || line_text.size() > 4096) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path + ".text",
            "dialogue text must contain between 1 and 4096 characters"
        );
        return false;
    }
    return true;
}

void finish_dialogue_edit(
    EditableDialogueDocument& editable,
    SourceTextResult& result
) {
    const bool was_playable = static_cast<bool>(compile(editable.before.source));
    finish_document_edit(editable.document, result);
    if (!result || !was_playable) return;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value,
        editable.path + ".lines",
        "dialogue edit would make this playable project invalid"
    );
}

template <typename Remap>
void remap_dialogue_line_translations(
    Object& root, std::string_view dialogue_id, Remap remap
) {
    auto* catalogs = mutable_array(root, "translations");
    if (!catalogs) return;
    const std::string prefix = "dialogues." + std::string(dialogue_id) + ".lines.";
    for (Json& value : *catalogs) {
        auto* catalog = std::get_if<Object>(&value.value);
        auto* entries = catalog ? mutable_array(*catalog, "entries") : nullptr;
        if (!entries) continue;
        for (auto entry = entries->begin(); entry != entries->end();) {
            auto* object = std::get_if<Object>(&entry->value);
            const auto* key = object ? string_member(*object, "id") : nullptr;
            if (!key || key->compare(0, prefix.size(), prefix) != 0) {
                ++entry;
                continue;
            }
            const std::string_view suffix = std::string_view(*key).substr(prefix.size());
            const auto dot = suffix.find('.');
            const auto index_text = suffix.substr(0, dot);
            const auto field = dot == std::string_view::npos ? std::string_view{} : suffix.substr(dot);
            std::size_t index = 0;
            const auto parsed = std::from_chars(index_text.begin(), index_text.end(), index);
            if ((field != ".text" && field != ".speaker") ||
                parsed.ec != std::errc{} || parsed.ptr != index_text.end() ||
                index >= 4096U || index_text != std::to_string(index)) {
                ++entry;
                continue;
            }
            const std::optional<std::size_t> new_index = remap(index);
            if (!new_index) {
                entry = entries->erase(entry);
            } else {
                if (*new_index != index) {
                    (*object)["id"] = Json{prefix + std::to_string(*new_index) + std::string(field)};
                }
                ++entry;
            }
        }
    }
}

}  // namespace

SourceTextResult update_source_map_cell_json(
    std::string_view source_json,
    std::string_view map_id,
    std::int64_t x,
    std::int64_t y,
    std::string_view terrain_id
) {
    SourceTextResult result;
    EditableMapDocument editable;
    if (!open_editable_map(source_json, map_id, editable, result)) return result;
    const std::string path = "$.maps[" + std::to_string(editable.index) +
                             "].terrain";
    if (x < 0 || y < 0 || x >= editable.width || y >= editable.height) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path,
            "cell coordinate is outside the map"
        );
        return result;
    }
    const std::uint64_t linear =
        static_cast<std::uint64_t>(y) *
            static_cast<std::uint64_t>(editable.width) +
        static_cast<std::uint64_t>(x);
    if (linear >= editable.terrain->size()) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path,
            "terrain does not contain the requested cell"
        );
        return result;
    }
    if (!valid_source_key(terrain_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path + "[" + std::to_string(linear) + "]",
            "expected stable source-key string"
        );
        return result;
    }
    (*editable.terrain)[static_cast<std::size_t>(linear)] =
        Json{std::string(terrain_id)};
    finish_map_edit(editable, result);
    return result;
}

SourceTextResult update_source_map_terrain_json(
    std::string_view source_json,
    std::string_view map_id,
    const std::vector<std::string>& terrain_ids
) {
    SourceTextResult result;
    EditableMapDocument editable;
    if (!open_editable_map(source_json, map_id, editable, result)) return result;
    const auto expected = static_cast<std::uint64_t>(editable.width) *
                          static_cast<std::uint64_t>(editable.height);
    if (terrain_ids.size() != expected) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps[" + std::to_string(editable.index) + "].terrain",
            "terrain length must equal map width times height"
        );
        return result;
    }
    editable.terrain->clear();
    editable.terrain->reserve(terrain_ids.size());
    for (std::size_t index = 0; index < terrain_ids.size(); ++index) {
        const std::string& terrain_id = terrain_ids[index];
        if (!valid_source_key(terrain_id)) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.maps[" + std::to_string(editable.index) + "].terrain[" +
                    std::to_string(index) + "]",
                "expected stable source-key string"
            );
            return result;
        }
        editable.terrain->push_back(Json{terrain_id});
    }
    finish_map_edit(editable, result);
    return result;
}

SourceTextResult resize_source_map_json(
    std::string_view source_json,
    std::string_view map_id,
    std::int64_t width,
    std::int64_t height,
    std::string_view fill_terrain
) {
    SourceTextResult result;
    EditableMapDocument editable;
    if (!open_editable_map(source_json, map_id, editable, result)) return result;
    const std::string path = "$.maps[" + std::to_string(editable.index) + "]";
    if (width < 1 || width > maximum_map_side || height < 1 ||
        height > maximum_map_side) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path,
            "map width and height must be between 1 and 256"
        );
        return result;
    }
    const auto old_size = static_cast<std::uint64_t>(editable.width) *
                          static_cast<std::uint64_t>(editable.height);
    if (editable.terrain->size() != old_size) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path + ".terrain",
            "terrain length must equal map width times height"
        );
        return result;
    }
    if (!valid_source_key(fill_terrain)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            path + ".terrain",
            "fill terrain must be a stable source-key string"
        );
        return result;
    }

    Array resized_surroundings;
    Array* manual_surroundings = nullptr;
    if (Object* outside = mutable_object(*editable.map, "surroundings")) {
        const std::string* mode = string_member(*outside, "mode");
        if (mode != nullptr && *mode == "manual") {
            const std::int64_t* depth = integer_member(*outside, "depth");
            manual_surroundings = mutable_array(*outside, "terrain");
            if (depth == nullptr || *depth < 1 || *depth > 8 ||
                manual_surroundings == nullptr) {
                refuse_edit(
                    result, SourceDiagnosticCode::invalid_value,
                    path + ".surroundings",
                    "manual surroundings must state a valid depth and terrain"
                );
                return result;
            }
            const auto old_outer_width = editable.width + 2 * *depth;
            const auto old_outer_height = editable.height + 2 * *depth;
            const auto old_expected = static_cast<std::uint64_t>(
                old_outer_width * old_outer_height -
                editable.width * editable.height
            );
            if (manual_surroundings->size() != old_expected) {
                refuse_edit(
                    result, SourceDiagnosticCode::invalid_value,
                    path + ".surroundings.terrain",
                    "manual surroundings length does not match map dimensions"
                );
                return result;
            }

            std::map<std::pair<std::int64_t, std::int64_t>, Json> old_ring;
            std::size_t ring_index = 0;
            for (std::int64_t y = -*depth;
                 y < editable.height + *depth; ++y) {
                for (std::int64_t x = -*depth;
                     x < editable.width + *depth; ++x) {
                    if (x >= 0 && y >= 0 && x < editable.width &&
                        y < editable.height) {
                        continue;
                    }
                    old_ring.emplace(
                        std::pair{x, y}, (*manual_surroundings)[ring_index++]
                    );
                }
            }
            const auto new_outer_width = width + 2 * *depth;
            const auto new_outer_height = height + 2 * *depth;
            resized_surroundings.reserve(static_cast<std::size_t>(
                new_outer_width * new_outer_height - width * height
            ));
            for (std::int64_t y = -*depth; y < height + *depth; ++y) {
                for (std::int64_t x = -*depth; x < width + *depth; ++x) {
                    if (x >= 0 && y >= 0 && x < width && y < height) {
                        continue;
                    }
                    if (const auto found = old_ring.find({x, y});
                        found != old_ring.end()) {
                        resized_surroundings.push_back(found->second);
                    } else if (x >= 0 && y >= 0 && x < editable.width &&
                               y < editable.height) {
                        resized_surroundings.push_back(
                            (*editable.terrain)[static_cast<std::size_t>(
                                y * editable.width + x
                            )]
                        );
                    } else {
                        resized_surroundings.push_back(
                            Json{std::string(fill_terrain)}
                        );
                    }
                }
            }
        }
    }

    Array resized;
    const auto new_size = static_cast<std::uint64_t>(width) *
                          static_cast<std::uint64_t>(height);
    resized.reserve(static_cast<std::size_t>(new_size));
    for (std::int64_t y = 0; y < height; ++y) {
        for (std::int64_t x = 0; x < width; ++x) {
            if (x < editable.width && y < editable.height) {
                const auto old_index = static_cast<std::size_t>(
                    y * editable.width + x
                );
                resized.push_back((*editable.terrain)[old_index]);
            } else {
                resized.push_back(Json{std::string(fill_terrain)});
            }
        }
    }
    (*editable.map)["width"] = Json{width};
    (*editable.map)["height"] = Json{height};
    *editable.terrain = std::move(resized);
    if (manual_surroundings != nullptr) {
        *manual_surroundings = std::move(resized_surroundings);
    }
    // Covered cells keep their coordinates when the top-left anchored map
    // grows, and cells clipped by a shrink disappear. If none remain, omit the
    // optional object rather than leave an invalid empty mask.
    if (Object* visibility =
            mutable_object(*editable.map, "visualVisibility")) {
        Array* hidden = mutable_array(*visibility, "hiddenCells");
        if (hidden == nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                path + ".visualVisibility.hiddenCells",
                "visual visibility must state its covered cells"
            );
            return result;
        }
        Array retained;
        for (const Json& value : *hidden) {
            const auto* cell = std::get_if<Object>(&value.value);
            const std::int64_t* x =
                cell == nullptr ? nullptr : integer_member(*cell, "x");
            const std::int64_t* y =
                cell == nullptr ? nullptr : integer_member(*cell, "y");
            if (x != nullptr && y != nullptr && *x >= 0 && *y >= 0 &&
                *x < width && *y < height) {
                retained.push_back(value);
            }
        }
        if (retained.empty()) {
            editable.map->erase("visualVisibility");
        } else {
            *hidden = std::move(retained);
        }
    }
    finish_map_edit(editable, result);
    return result;
}

SourceTextResult add_source_map_json(
    std::string_view source_json,
    std::string_view map_id,
    std::string_view name,
    std::int64_t width,
    std::int64_t height,
    std::string_view fill_terrain
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    if (!valid_source_key(map_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "map id must be a stable source-key string"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "map name must contain between 1 and 160 characters"
        );
        return result;
    }
    if (width < 1 || width > maximum_map_side || height < 1 ||
        height > maximum_map_side) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "map width and height must be between 1 and 256"
        );
        return result;
    }
    if (!valid_source_key(fill_terrain)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "fill terrain must be a stable source-key string"
        );
        return result;
    }

    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    if (root == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$",
            "expected object"
        );
        return result;
    }
    const auto maps_member = root->find("maps");
    auto* maps = maps_member == root->end()
                     ? nullptr
                     : std::get_if<Array>(&maps_member->second.value);
    if (maps == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "expected array"
        );
        return result;
    }
    for (const Json& map_value : *maps) {
        const auto* map = std::get_if<Object>(&map_value.value);
        if (map == nullptr) continue;
        const auto found_id = map->find("id");
        if (found_id == map->end()) continue;
        const auto* existing = std::get_if<std::string>(&found_id->second.value);
        if (existing != nullptr && *existing == map_id) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.maps",
                "map id already exists"
            );
            return result;
        }
    }

    Array terrain;
    const auto area = static_cast<std::uint64_t>(width) *
                      static_cast<std::uint64_t>(height);
    terrain.reserve(static_cast<std::size_t>(area));
    for (std::uint64_t index = 0; index < area; ++index) {
        terrain.push_back(Json{std::string(fill_terrain)});
    }
    Object added;
    added.emplace("id", Json{std::string(map_id)});
    added.emplace("name", Json{std::string(name)});
    added.emplace("width", Json{width});
    added.emplace("height", Json{height});
    added.emplace("terrain", Json{std::move(terrain)});
    maps->push_back(Json{std::move(added)});
    finish_document_edit(document, result);
    return result;
}

SourceTextResult add_source_campaign_chapter_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view after_node_id,
    std::string_view map_id,
    std::string_view map_name,
    std::string_view story_node_id,
    std::string_view story_name,
    std::string_view battle_node_id,
    std::string_view battle_name,
    std::string_view fill_terrain,
    std::string_view transition_id
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    if (!compile(before.source)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "a new chapter can only be added to a playable campaign"
        );
        return result;
    }
    for (const auto& [value, label] : {
             std::pair{campaign_id, "campaign"},
             std::pair{after_node_id, "preceding encounter"},
             std::pair{map_id, "map"},
             std::pair{story_node_id, "story node"},
             std::pair{battle_node_id, "battle node"},
             std::pair{fill_terrain, "fill terrain"},
         }) {
        if (!valid_source_key(value)) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.campaigns",
                std::string(label) +
                    " id must be a stable source-key string"
            );
            return result;
        }
    }
    for (const auto& [value, label] : {
             std::pair{map_name, "map"},
             std::pair{story_name, "story"},
             std::pair{battle_name, "battle"},
         }) {
        if (value.empty() || value.size() > 160) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.campaigns",
                std::string(label) +
                    " name must contain between 1 and 160 characters"
            );
            return result;
        }
    }
    const std::string to_story_id =
        std::string(story_node_id) + "_begins";
    const std::string to_battle_id =
        std::string(battle_node_id) + "_begins";
    const std::string battle_complete_id =
        std::string(battle_node_id) + "_complete";
    if (!valid_source_key(to_story_id) || !valid_source_key(to_battle_id) ||
        !valid_source_key(battle_complete_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "chapter ids are too long to form portable transitions"
        );
        return result;
    }

    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* maps = root == nullptr ? nullptr : mutable_array(*root, "maps");
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    if (maps == nullptr || campaigns == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$",
            "maps and campaigns must be arrays"
        );
        return result;
    }
    if (find_object_by_id(*maps, map_id) != nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "map id already exists"
        );
        return result;
    }

    std::size_t campaign_index = 0;
    Object* campaign =
        find_object_by_id(*campaigns, campaign_id, &campaign_index);
    Object* flow = campaign == nullptr ? nullptr : mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    if (campaign == nullptr || nodes == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "campaign or campaign flow was not found"
        );
        return result;
    }
    if (find_object_by_id(*nodes, story_node_id) != nullptr ||
        find_object_by_id(*nodes, battle_node_id) != nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "chapter node id already exists"
        );
        return result;
    }

    std::size_t after_index = 0;
    Object* preceding =
        find_object_by_id(*nodes, after_node_id, &after_index);
    const std::string node_path = campaign_path + ".flow.nodes[" +
                                  std::to_string(after_index) + "]";
    const std::string* preceding_kind =
        preceding == nullptr ? nullptr : string_member(*preceding, "kind");
    const std::string* preceding_map_id =
        preceding == nullptr ? nullptr : string_member(*preceding, "mapId");
    Array* preceding_placements =
        preceding == nullptr ? nullptr : mutable_array(*preceding, "placements");
    Array* preceding_transitions =
        preceding == nullptr ? nullptr : mutable_array(*preceding, "transitions");
    if (preceding == nullptr || preceding_kind == nullptr ||
        *preceding_kind != "encounter" || preceding_map_id == nullptr ||
        preceding_placements == nullptr || preceding_transitions == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path,
            "the preceding node must be an encounter with a map and placements"
        );
        return result;
    }
    Object* previous_transition = nullptr;
    if (!transition_id.empty()) {
        previous_transition = find_object_by_id(
            *preceding_transitions, transition_id
        );
    } else if (preceding_transitions->size() == 1) {
        auto* only_route =
            std::get_if<Object>(&preceding_transitions->front().value);
        if (only_route != nullptr &&
            only_route->find("when") == only_route->end()) {
            previous_transition = only_route;
        }
    }
    const std::string* previous_target = previous_transition == nullptr
                                             ? nullptr
                                             : string_member(
                                                   *previous_transition,
                                                   "targetNodeId"
                                               );
    if (previous_target == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path + ".transitions",
            "choose an existing route for the new chapter"
        );
        return result;
    }
    const std::string old_target = *previous_target;

    Object* preceding_map = find_object_by_id(*maps, *preceding_map_id);
    const std::int64_t* width =
        preceding_map == nullptr ? nullptr : integer_member(*preceding_map, "width");
    const std::int64_t* height = preceding_map == nullptr
                                     ? nullptr
                                     : integer_member(*preceding_map, "height");
    if (width == nullptr || height == nullptr || *width < 1 || *height < 1 ||
        *width > maximum_map_side || *height > maximum_map_side) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path + ".mapId",
            "the preceding encounter map has invalid dimensions"
        );
        return result;
    }

    const auto transition = [](
                                std::string id,
                                std::string target
                            ) -> Json {
        Object value;
        value.emplace("id", Json{std::move(id)});
        value.emplace("targetNodeId", Json{std::move(target)});
        value.emplace("priority", Json{std::int64_t{0}});
        return Json{std::move(value)};
    };

    Array terrain;
    const auto area = static_cast<std::uint64_t>(*width) *
                      static_cast<std::uint64_t>(*height);
    terrain.reserve(static_cast<std::size_t>(area));
    for (std::uint64_t index = 0; index < area; ++index) {
        terrain.push_back(Json{std::string(fill_terrain)});
    }
    Object surroundings;
    surroundings.emplace("mode", Json{std::string{"continue"}});
    surroundings.emplace("depth", Json{std::int64_t{3}});
    Object added_map;
    added_map.emplace("id", Json{std::string(map_id)});
    added_map.emplace("name", Json{std::string(map_name)});
    added_map.emplace("width", Json{*width});
    added_map.emplace("height", Json{*height});
    added_map.emplace("terrain", Json{std::move(terrain)});
    added_map.emplace("surroundings", Json{std::move(surroundings)});
    maps->push_back(Json{std::move(added_map)});

    Object story;
    story.emplace("id", Json{std::string(story_node_id)});
    story.emplace("name", Json{std::string(story_name)});
    story.emplace("kind", Json{std::string{"story"}});
    story.emplace(
        "transitions",
        Json{Array{transition(to_battle_id, std::string(battle_node_id))}}
    );

    Object battle;
    battle.emplace("id", Json{std::string(battle_node_id)});
    battle.emplace("name", Json{std::string(battle_name)});
    battle.emplace("kind", Json{std::string{"encounter"}});
    battle.emplace("mapId", Json{std::string(map_id)});
    copy_chapter_battle_setup(*preceding, *preceding_placements, battle);
    battle.emplace(
        "transitions",
        Json{Array{transition(battle_complete_id, old_target)}}
    );

    if (transition_id.empty()) {
        *preceding_transitions =
            Array{transition(to_story_id, std::string(story_node_id))};
    } else {
        (*previous_transition)["targetNodeId"] = Json{std::string(story_node_id)};
    }
    nodes->insert(
        nodes->begin() + static_cast<std::ptrdiff_t>(after_index + 1),
        Json{std::move(story)}
    );
    nodes->insert(
        nodes->begin() + static_cast<std::ptrdiff_t>(after_index + 2),
        Json{std::move(battle)}
    );

    finish_document_edit(document, result);
    if (!result) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled =
        after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result,
        SourceDiagnosticCode::invalid_value,
        campaign_path + ".flow.nodes",
        "new chapter would make this playable project invalid"
    );
    return result;
}

SourceTextResult move_source_campaign_chapter_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view story_node_id,
    std::int64_t direction
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    if (!compile(before.source)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "a chapter can only be moved in a playable campaign"
        );
        return result;
    }
    if (!valid_source_key(campaign_id) ||
        !valid_source_key(story_node_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "campaign and story node ids must be stable source-key strings"
        );
        return result;
    }
    if (direction != -1 && direction != 1) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "chapter direction must be -1 for earlier or 1 for later"
        );
        return result;
    }

    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    Object* flow = campaign == nullptr
                       ? nullptr
                       : mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    auto entry_member = flow == nullptr ? Object::iterator{}
                                        : flow->find("entryNodeId");
    std::string* entry =
        flow == nullptr || entry_member == flow->end()
            ? nullptr
            : std::get_if<std::string>(&entry_member->second.value);
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    if (campaign == nullptr || nodes == nullptr || entry == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow",
            "campaign flow with an entry and nodes was not found"
        );
        return result;
    }

    std::set<std::string> event_flags;
    for (Json& value : *nodes) {
        auto* node = std::get_if<Object>(&value.value);
        if (node == nullptr) continue;
        if (Array* hidden = mutable_array(*node, "hiddenItems")) {
            for (const Json& stored : *hidden) {
                const auto* item = std::get_if<Object>(&stored.value);
                const auto* flag = item == nullptr ? nullptr : string_member(*item, "flagId");
                if (flag != nullptr) event_flags.insert(*flag);
            }
        }
        Array* placements = mutable_array(*node, "placements");
        if (placements == nullptr) continue;
        for (Json& stored : *placements) {
            auto* placement = std::get_if<Object>(&stored.value);
            Object* talk = placement == nullptr ? nullptr : mutable_object(*placement, "talk");
            const std::string* flag = talk == nullptr ? nullptr : string_member(*talk, "replyFlagId");
            if (flag != nullptr) event_flags.insert(*flag);
        }
    }
    const auto primary_transition = [&event_flags](Object& node) -> Object* {
        Array* transitions = mutable_array(node, "transitions");
        if (transitions == nullptr) return nullptr;
        Object* best = nullptr;
        std::int64_t best_priority =
            std::numeric_limits<std::int64_t>::max();
        bool chosen_event = true;
        for (Json& value : *transitions) {
            auto* transition = std::get_if<Object>(&value.value);
            const std::int64_t* priority =
                transition == nullptr
                    ? nullptr
                    : integer_member(*transition, "priority");
            const std::string* target =
                transition == nullptr
                    ? nullptr
                    : string_member(*transition, "targetNodeId");
            if (priority == nullptr || target == nullptr || target->empty()) {
                continue;
            }
            const auto when = transition->find("when");
            const bool event_route = when != transition->end() && std::any_of(
                event_flags.begin(), event_flags.end(),
                [&](const auto& flag) { return reads_world_flag(when->second, flag); }
            );
            if ((event_route && !chosen_event) ||
                (event_route == chosen_event && *priority >= best_priority)) continue;
            best = transition;
            best_priority = *priority;
            chosen_event = event_route;
        }
        return best;
    };
    const auto transition_target = [](Object* transition) -> std::string* {
        if (transition == nullptr) return nullptr;
        const auto found = transition->find("targetNodeId");
        return found == transition->end()
                   ? nullptr
                   : std::get_if<std::string>(&found->second.value);
    };

    std::vector<Object*> route;
    std::set<std::string> visited;
    std::string current_id = *entry;
    while (!current_id.empty() && visited.insert(current_id).second) {
        Object* node = find_object_by_id(*nodes, current_id);
        if (node == nullptr) break;
        route.push_back(node);
        std::string* target = transition_target(primary_transition(*node));
        if (target == nullptr) break;
        current_id = *target;
    }

    std::size_t selected_index = route.size();
    for (std::size_t index = 0; index < route.size(); ++index) {
        const std::string* id = string_member(*route[index], "id");
        if (id != nullptr && *id == story_node_id) {
            selected_index = index;
            break;
        }
    }
    if (selected_index == route.size()) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "the selected story is not on the campaign's primary route"
        );
        return result;
    }
    if ((direction < 0 && selected_index < 2) ||
        (direction > 0 && selected_index + 3 >= route.size())) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            direction < 0 ? "the selected chapter is already first"
                          : "the selected chapter is already last"
        );
        return result;
    }

    const std::size_t left_index =
        direction < 0 ? selected_index - 2 : selected_index;
    const std::size_t right_index = left_index + 2;
    Object* left_story = route[left_index];
    Object* left_battle = route[left_index + 1];
    Object* right_story = route[right_index];
    Object* right_battle = route[right_index + 1];
    const std::string* left_story_kind =
        string_member(*left_story, "kind");
    const std::string* left_battle_kind =
        string_member(*left_battle, "kind");
    const std::string* right_story_kind =
        string_member(*right_story, "kind");
    const std::string* right_battle_kind =
        string_member(*right_battle, "kind");
    const std::string* left_story_member =
        string_member(*left_story, "id");
    const std::string* left_battle_member =
        string_member(*left_battle, "id");
    const std::string* right_story_member =
        string_member(*right_story, "id");
    const std::string* right_battle_member =
        string_member(*right_battle, "id");
    if (left_story_kind == nullptr || *left_story_kind != "story" ||
        left_battle_kind == nullptr || *left_battle_kind != "encounter" ||
        right_story_kind == nullptr || *right_story_kind != "story" ||
        right_battle_kind == nullptr || *right_battle_kind != "encounter" ||
        left_story_member == nullptr || left_battle_member == nullptr ||
        right_story_member == nullptr || right_battle_member == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "chapter order needs adjacent Story and Battle pairs"
        );
        return result;
    }
    const std::string left_story_id = *left_story_member;
    const std::string left_battle_id = *left_battle_member;
    const std::string right_story_id = *right_story_member;
    const std::string right_battle_id = *right_battle_member;
    Object* left_story_transition = primary_transition(*left_story);
    Object* left_battle_transition = primary_transition(*left_battle);
    Object* right_story_transition = primary_transition(*right_story);
    Object* right_battle_transition = primary_transition(*right_battle);
    std::string* left_story_target =
        transition_target(left_story_transition);
    std::string* left_battle_target =
        transition_target(left_battle_transition);
    std::string* right_story_target =
        transition_target(right_story_transition);
    std::string* right_battle_target =
        transition_target(right_battle_transition);
    Object* incoming_transition =
        left_index == 0 ? nullptr : primary_transition(*route[left_index - 1]);
    std::string* incoming_target =
        left_index == 0 ? entry : transition_target(incoming_transition);
    if (left_story_target == nullptr ||
        *left_story_target != left_battle_id ||
        left_battle_target == nullptr ||
        *left_battle_target != right_story_id ||
        right_story_target == nullptr ||
        *right_story_target != right_battle_id ||
        right_battle_target == nullptr || right_battle_target->empty() ||
        incoming_target == nullptr || *incoming_target != left_story_id) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "chapter order needs intact adjacent Story and Battle pairs"
        );
        return result;
    }

    const std::string after_right_id = *right_battle_target;
    *incoming_target = right_story_id;
    *right_battle_target = left_story_id;
    *left_battle_target = after_right_id;

    finish_document_edit(document, result);
    if (!result) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled =
        after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result,
        SourceDiagnosticCode::invalid_value,
        campaign_path + ".flow.nodes",
        "moving this chapter would make the playable campaign invalid"
    );
    return result;
}

SourceTextResult add_source_campaign_branch_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view from_node_id,
    std::string_view target_node_id,
    std::string_view objective_id,
    std::string_view objective_result,
    std::string_view map_id,
    std::string_view map_name,
    std::string_view story_node_id,
    std::string_view story_name,
    std::string_view battle_node_id,
    std::string_view battle_name,
    std::string_view fill_terrain
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    if (!compile(before.source)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "an alternate chapter can only be added to a playable campaign"
        );
        return result;
    }
    for (const auto& [value, label] : {
             std::pair{campaign_id, "campaign"},
             std::pair{from_node_id, "source encounter"},
             std::pair{target_node_id, "rejoin destination"},
             std::pair{objective_id, "objective"},
             std::pair{map_id, "map"},
             std::pair{story_node_id, "story node"},
             std::pair{battle_node_id, "battle node"},
             std::pair{fill_terrain, "fill terrain"},
         }) {
        if (!valid_source_key(value)) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.campaigns",
                std::string(label) +
                    " id must be a stable source-key string"
            );
            return result;
        }
    }
    if (objective_result != "victory" && objective_result != "defeat") {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "alternate chapter objective result must be victory or defeat"
        );
        return result;
    }
    for (const auto& [value, label] : {
             std::pair{map_name, "map"},
             std::pair{story_name, "story"},
             std::pair{battle_name, "battle"},
         }) {
        if (value.empty() || value.size() > 160) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                "$.campaigns",
                std::string(label) +
                    " name must contain between 1 and 160 characters"
            );
            return result;
        }
    }
    const std::string to_story_id = std::string(story_node_id) + "_begins";
    const std::string to_battle_id = std::string(battle_node_id) + "_begins";
    const std::string battle_complete_id =
        std::string(battle_node_id) + "_complete";
    if (!valid_source_key(to_story_id) || !valid_source_key(to_battle_id) ||
        !valid_source_key(battle_complete_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.campaigns",
            "alternate chapter ids are too long to form portable transitions"
        );
        return result;
    }

    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_json,
            "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* maps = root == nullptr ? nullptr : mutable_array(*root, "maps");
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    if (maps == nullptr || campaigns == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$",
            "maps and campaigns must be arrays"
        );
        return result;
    }
    if (find_object_by_id(*maps, map_id) != nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            "$.maps",
            "map id already exists"
        );
        return result;
    }

    std::size_t campaign_index = 0;
    Object* campaign =
        find_object_by_id(*campaigns, campaign_id, &campaign_index);
    Object* flow = campaign == nullptr ? nullptr : mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    if (campaign == nullptr || nodes == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "campaign or campaign flow was not found"
        );
        return result;
    }
    if (find_object_by_id(*nodes, story_node_id) != nullptr ||
        find_object_by_id(*nodes, battle_node_id) != nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "alternate chapter node id already exists"
        );
        return result;
    }
    if (find_object_by_id(*nodes, target_node_id) == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "alternate chapter rejoin destination was not found"
        );
        return result;
    }

    std::size_t from_index = 0;
    Object* from = find_object_by_id(*nodes, from_node_id, &from_index);
    const std::string node_path = campaign_path + ".flow.nodes[" +
                                  std::to_string(from_index) + "]";
    const std::string* from_kind =
        from == nullptr ? nullptr : string_member(*from, "kind");
    const std::string* from_map_id =
        from == nullptr ? nullptr : string_member(*from, "mapId");
    Array* from_placements =
        from == nullptr ? nullptr : mutable_array(*from, "placements");
    Array* from_objectives =
        from == nullptr ? nullptr : mutable_array(*from, "objectiveIds");
    Array* from_transitions =
        from == nullptr ? nullptr : mutable_array(*from, "transitions");
    if (from == nullptr || from_kind == nullptr || *from_kind != "encounter" ||
        from_map_id == nullptr || from_placements == nullptr ||
        from_objectives == nullptr || from_transitions == nullptr ||
        from_transitions->empty()) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path,
            "the source must be a playable encounter with a route and objective"
        );
        return result;
    }
    const bool has_objective = std::any_of(
        from_objectives->begin(), from_objectives->end(),
        [&](const Json& value) {
            const auto* id = std::get_if<std::string>(&value.value);
            return id != nullptr && *id == objective_id;
        }
    );
    if (!has_objective) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path + ".objectiveIds",
            "the branch objective must belong to the source encounter"
        );
        return result;
    }

    std::int64_t maximum_priority = -10;
    Object* unconditional = nullptr;
    for (Json& value : *from_transitions) {
        auto* transition = std::get_if<Object>(&value.value);
        if (transition == nullptr) continue;
        const std::string* transition_id = string_member(*transition, "id");
        if (transition_id != nullptr && *transition_id == to_story_id) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                node_path + ".transitions",
                "alternate chapter transition id already exists"
            );
            return result;
        }
        if (transition->find("when") == transition->end()) {
            if (unconditional != nullptr || from_transitions->size() != 1) {
                refuse_edit(
                    result,
                    SourceDiagnosticCode::invalid_value,
                    node_path + ".transitions",
                    "condition the fallback route before adding another path"
                );
                return result;
            }
            unconditional = transition;
        }
        const std::int64_t* priority = integer_member(*transition, "priority");
        if (priority != nullptr) maximum_priority = std::max(maximum_priority, *priority);
    }
    if (maximum_priority > std::numeric_limits<std::int64_t>::max() - 10) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path + ".transitions",
            "alternate chapter cannot follow the current transition priority"
        );
        return result;
    }
    if (unconditional != nullptr) {
        Object condition;
        condition.emplace("kind", Json{std::string{"objectiveResult"}});
        condition.emplace("objectiveId", Json{std::string(objective_id)});
        condition.emplace(
            "result",
            Json{std::string{
                objective_result == "victory" ? "defeat" : "victory"
            }}
        );
        unconditional->emplace("when", Json{std::move(condition)});
    }

    Object* from_map = find_object_by_id(*maps, *from_map_id);
    const std::int64_t* width =
        from_map == nullptr ? nullptr : integer_member(*from_map, "width");
    const std::int64_t* height =
        from_map == nullptr ? nullptr : integer_member(*from_map, "height");
    if (width == nullptr || height == nullptr || *width < 1 || *height < 1 ||
        *width > maximum_map_side || *height > maximum_map_side) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            node_path + ".mapId",
            "the source encounter map has invalid dimensions"
        );
        return result;
    }

    const auto transition = [](
                                std::string id,
                                std::string target,
                                std::int64_t priority = 0
                            ) -> Json {
        Object value;
        value.emplace("id", Json{std::move(id)});
        value.emplace("targetNodeId", Json{std::move(target)});
        value.emplace("priority", Json{priority});
        return Json{std::move(value)};
    };

    Array terrain;
    const auto area = static_cast<std::uint64_t>(*width) *
                      static_cast<std::uint64_t>(*height);
    terrain.reserve(static_cast<std::size_t>(area));
    for (std::uint64_t index = 0; index < area; ++index) {
        terrain.push_back(Json{std::string(fill_terrain)});
    }
    Object surroundings;
    surroundings.emplace("mode", Json{std::string{"continue"}});
    surroundings.emplace("depth", Json{std::int64_t{3}});
    Object added_map;
    added_map.emplace("id", Json{std::string(map_id)});
    added_map.emplace("name", Json{std::string(map_name)});
    added_map.emplace("width", Json{*width});
    added_map.emplace("height", Json{*height});
    added_map.emplace("terrain", Json{std::move(terrain)});
    added_map.emplace("surroundings", Json{std::move(surroundings)});
    maps->push_back(Json{std::move(added_map)});

    Object story;
    story.emplace("id", Json{std::string(story_node_id)});
    story.emplace("name", Json{std::string(story_name)});
    story.emplace("kind", Json{std::string{"story"}});
    story.emplace(
        "transitions",
        Json{Array{transition(to_battle_id, std::string(battle_node_id))}}
    );

    Object battle;
    battle.emplace("id", Json{std::string(battle_node_id)});
    battle.emplace("name", Json{std::string(battle_name)});
    battle.emplace("kind", Json{std::string{"encounter"}});
    battle.emplace("mapId", Json{std::string(map_id)});
    copy_chapter_battle_setup(*from, *from_placements, battle);
    battle.emplace(
        "transitions",
        Json{Array{transition(
            battle_complete_id, std::string(target_node_id)
        )}}
    );

    auto source_route = transition(
        to_story_id,
        std::string(story_node_id),
        maximum_priority + 10
    );
    auto* source_route_object = std::get_if<Object>(&source_route.value);
    Object condition;
    condition.emplace("kind", Json{std::string{"objectiveResult"}});
    condition.emplace("objectiveId", Json{std::string(objective_id)});
    condition.emplace("result", Json{std::string(objective_result)});
    source_route_object->emplace("when", Json{std::move(condition)});
    from_transitions->push_back(std::move(source_route));
    nodes->insert(
        nodes->begin() + static_cast<std::ptrdiff_t>(from_index + 1),
        Json{std::move(story)}
    );
    nodes->insert(
        nodes->begin() + static_cast<std::ptrdiff_t>(from_index + 2),
        Json{std::move(battle)}
    );

    finish_document_edit(document, result);
    if (!result) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result,
        SourceDiagnosticCode::invalid_value,
        campaign_path + ".flow.nodes",
        "alternate chapter would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_map_surroundings_json(
    std::string_view source_json,
    std::string_view map_id,
    std::string_view mode,
    std::string_view colour,
    std::int64_t depth,
    const std::vector<std::string>& terrain_ids,
    std::string_view fill_terrain
) {
    SourceTextResult result;
    EditableMapDocument editable;
    if (!open_editable_map(source_json, map_id, editable, result)) return result;
    const std::string path = "$.maps[" + std::to_string(editable.index) +
                             "].surroundings";
    if (mode == "none") {
        editable.map->erase("surroundings");
        finish_map_edit(editable, result);
        return result;
    }
    if (mode != "solid" && mode != "automatic" && mode != "continue" &&
        mode != "fill" && mode != "blend" && mode != "manual") {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path,
            "surroundings mode must be continue, fill, blend, solid, "
            "automatic, manual, or none"
        );
        return result;
    }
    const bool colour_shaped =
        colour.size() == 7 && colour.front() == '#' &&
        std::all_of(
            colour.begin() + 1, colour.end(),
            [](unsigned char character) { return std::isxdigit(character); }
        );
    if ((mode == "solid" && (!colour_shaped || depth != 0 ||
                              !terrain_ids.empty() || !fill_terrain.empty())) ||
        (mode != "solid" && !colour.empty())) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path,
            "solid surroundings require only a #RRGGBB colour"
        );
        return result;
    }
    if (mode != "solid" && (depth < 1 || depth > 8)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path + ".depth",
            "terrain surroundings depth must be between 1 and 8"
        );
        return result;
    }
    const auto outer_width = static_cast<std::uint64_t>(editable.width) +
                             2U * static_cast<std::uint64_t>(depth);
    const auto outer_height = static_cast<std::uint64_t>(editable.height) +
                              2U * static_cast<std::uint64_t>(depth);
    const auto expected = outer_width * outer_height -
                          static_cast<std::uint64_t>(editable.width) *
                              static_cast<std::uint64_t>(editable.height);
    if (((mode == "automatic" || mode == "continue" || mode == "fill" ||
          mode == "blend") && !terrain_ids.empty()) ||
        (mode == "manual" && terrain_ids.size() != expected)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path + ".terrain",
            "manual surroundings require exactly " +
                std::to_string(expected) + " perimeter cells"
        );
        return result;
    }
    for (const std::string& terrain : terrain_ids) {
        if (valid_source_key(terrain)) continue;
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, path + ".terrain",
            "surrounding terrain ids must be stable source-key strings"
        );
        return result;
    }
    const bool chooses_terrain = mode == "fill" || mode == "blend";
    if ((chooses_terrain && !valid_source_key(fill_terrain)) ||
        (!chooses_terrain && !fill_terrain.empty())) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            path + ".terrainId",
            "fill and blend surroundings require one stable terrain id"
        );
        return result;
    }

    Object outside;
    outside.emplace("mode", Json{std::string(mode)});
    if (mode == "solid") {
        outside.emplace("color", Json{std::string(colour)});
    } else {
        outside.emplace("depth", Json{depth});
    }
    if (mode == "manual") {
        Array terrain;
        terrain.reserve(terrain_ids.size());
        for (const std::string& id : terrain_ids) {
            terrain.push_back(Json{id});
        }
        outside.emplace("terrain", Json{std::move(terrain)});
    } else if (chooses_terrain) {
        outside.emplace("terrainId", Json{std::string(fill_terrain)});
    }
    (*editable.map)["surroundings"] = Json{std::move(outside)};
    finish_map_edit(editable, result);
    return result;
}

SourceTextResult set_source_map_visual_visibility_json(
    std::string_view source_json,
    std::string_view map_id,
    std::int64_t reveal_radius,
    const std::vector<std::int64_t>& cell_indices
) {
    SourceTextResult result;
    EditableMapDocument editable;
    if (!open_editable_map(source_json, map_id, editable, result)) return result;
    const std::string path = "$.maps[" + std::to_string(editable.index) +
                             "].visualVisibility";
    if (cell_indices.empty()) {
        editable.map->erase("visualVisibility");
        finish_map_edit(editable, result);
        return result;
    }
    if (reveal_radius < 0 || reveal_radius > 8) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            path + ".revealRadius",
            "visual reveal radius must be between 0 and 8"
        );
        return result;
    }
    const auto area = editable.width * editable.height;
    std::set<std::int64_t> seen;
    Array cells;
    cells.reserve(cell_indices.size());
    for (const std::int64_t index : cell_indices) {
        if (index < 0 || index >= area || !seen.insert(index).second) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                path + ".hiddenCells",
                index < 0 || index >= area
                    ? "covered cell is outside this map"
                    : "covered cell is listed twice"
            );
            return result;
        }
        Object cell;
        cell.emplace("x", Json{index % editable.width});
        cell.emplace("y", Json{index / editable.width});
        cells.push_back(Json{std::move(cell)});
    }
    Object visibility;
    visibility.emplace("revealRadius", Json{reveal_radius});
    visibility.emplace("hiddenCells", Json{std::move(cells)});
    (*editable.map)["visualVisibility"] = Json{std::move(visibility)};
    finish_map_edit(editable, result);
    return result;
}

SourceTextResult move_source_placement_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id,
    std::int64_t x,
    std::int64_t y
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    if (!valid_source_key(placement_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            editable.node_path + ".placements",
            "placement id must be a stable source-key string"
        );
        return result;
    }

    std::size_t placement_index = 0;
    Object* placement =
        find_object_by_id(
            *editable.placements, placement_id, &placement_index
        );
    const std::string placement_path = editable.node_path + ".placements[" +
                                       std::to_string(placement_index) + "]";
    if (placement == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            editable.node_path + ".placements",
            "placement '" + std::string(placement_id) + "' was not found"
        );
        return result;
    }

    if (!placement_destination_is_valid(
            editable, x, y, placement, placement_path, result
        )) {
        return result;
    }

    (*placement)["x"] = Json{x};
    (*placement)["y"] = Json{y};
    finish_encounter_edit(editable, result, placement_path);
    return result;
}

SourceTextResult add_source_placement_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id,
    std::string_view unit_type_id,
    std::string_view side,
    std::string_view member_id,
    std::int64_t x,
    std::int64_t y,
    bool battle_only
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string placements_path = editable.node_path + ".placements";
    if (!valid_source_key(placement_id) || !valid_source_key(unit_type_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement and unit type ids must be stable source-key strings"
        );
        return result;
    }
    if (side != "first" && side != "second") {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement side must be 'first' or 'second'"
        );
        return result;
    }
    if ((battle_only && (side != "first" || !member_id.empty())) ||
        (!battle_only && side == "first" && !valid_source_key(member_id)) ||
        (side == "second" && !member_id.empty())) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "allies need a roster member or battle-only status; enemies use neither"
        );
        return result;
    }
    if (find_object_by_id(*editable.placements, placement_id) != nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement id already exists"
        );
        return result;
    }
    if (editable.placements->size() >= 4096) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "encounter cannot contain more than 4096 placements"
        );
        return result;
    }
    if (!placement_destination_is_valid(
            editable, x, y, nullptr, placements_path, result
        )) {
        return result;
    }

    Object added;
    added.emplace("id", Json{std::string(placement_id)});
    if (battle_only) {
        const auto& campaigns = editable.before.source.campaigns;
        const auto campaign_key = core::stable_content_id_v1(campaign_id);
        const auto campaign = std::find_if(campaigns.begin(), campaigns.end(),
            [campaign_key](const auto& candidate) { return candidate.id == campaign_key; });
        const auto key = core::stable_content_id_v1(placement_id);
        const auto matches = [key](const auto& member) { return member.id == key; };
        if (campaign != campaigns.end() &&
            std::any_of(campaign->roster.begin(), campaign->roster.end(), matches)) {
            refuse_edit(result, SourceDiagnosticCode::invalid_value, placements_path,
                "a battle-only ally cannot reuse a roster member id");
            return result;
        }
        added.emplace("battleOnly", Json{true});
    } else if (!member_id.empty()) {
        added.emplace("memberId", Json{std::string(member_id)});
    }
    added.emplace("unitTypeId", Json{std::string(unit_type_id)});
    added.emplace("side", Json{std::string(side)});
    added.emplace("x", Json{x});
    added.emplace("y", Json{y});
    editable.placements->push_back(Json{std::move(added)});
    finish_encounter_edit(editable, result, placements_path);
    return result;
}

SourceTextResult set_source_placement_minimum_players_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id,
    std::int64_t minimum_players
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string placements_path = editable.node_path + ".placements";
    if (!valid_source_key(placement_id) ||
        (minimum_players != 1 && minimum_players != 2)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement id must be stable and minimum players must be 1 or 2"
        );
        return result;
    }
    std::size_t placement_index = 0;
    Object* placement = find_object_by_id(
        *editable.placements, placement_id, &placement_index
    );
    if (placement == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement '" + std::string(placement_id) + "' was not found"
        );
        return result;
    }
    const std::string placement_path = placements_path + "[" +
                                       std::to_string(placement_index) + "]";
    const std::string* side = string_member(*placement, "side");
    const std::int64_t* player = integer_member(*placement, "player");
    const bool player_two = player != nullptr && *player == 2;
    const bool conditional_opponent = side != nullptr && *side == "second";
    const bool conditional_ally =
        side != nullptr && *side == "first" && player_two;
    if (minimum_players == 2 && !conditional_opponent && !conditional_ally) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placement_path + ".minimumPlayers",
            "only opponents or Player 2 allies can require two players"
        );
        return result;
    }
    if (minimum_players == 1) {
        placement->erase("minimumPlayers");
    } else {
        (*placement)["minimumPlayers"] = Json{minimum_players};
    }
    finish_encounter_edit(editable, result, placement_path);
    return result;
}

SourceTextResult set_source_placement_player_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id,
    std::int64_t player
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string placements_path = editable.node_path + ".placements";
    if (!valid_source_key(placement_id) || (player != 1 && player != 2)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement id must be stable and player must be 1 or 2"
        );
        return result;
    }
    std::size_t placement_index = 0;
    Object* placement = find_object_by_id(
        *editable.placements, placement_id, &placement_index
    );
    if (placement == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement '" + std::string(placement_id) + "' was not found"
        );
        return result;
    }
    const std::string placement_path = placements_path + "[" +
                                       std::to_string(placement_index) + "]";
    const std::string* side = string_member(*placement, "side");
    if (side == nullptr || *side != "first") {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placement_path + ".player",
            "only allied placements can belong to a local player"
        );
        return result;
    }
    if (player == 1) {
        placement->erase("player");
        // A conditional ally is valid only as Player 2's distinct army. When
        // an editor returns it to Player 1, return it to the solo baseline too
        // rather than leaving a half-valid placement behind.
        placement->erase("minimumPlayers");
    } else {
        (*placement)["player"] = Json{player};
    }
    finish_encounter_edit(editable, result, placement_path);
    return result;
}

SourceTextResult set_source_placement_talkable_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id,
    bool talkable
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string placements_path = editable.node_path + ".placements";
    if (!valid_source_key(placement_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement id must be a stable source-key string"
        );
        return result;
    }
    std::size_t placement_index = 0;
    Object* placement = find_object_by_id(
        *editable.placements, placement_id, &placement_index
    );
    if (placement == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement '" + std::string(placement_id) + "' was not found"
        );
        return result;
    }
    const std::string placement_path = placements_path + "[" +
                                       std::to_string(placement_index) + "]";
    const std::string* side = string_member(*placement, "side");
    if (talkable && (side == nullptr || *side != "second")) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placement_path + ".talk",
            "only opposing characters can become talkable"
        );
        return result;
    }

    Object* existing_talk = mutable_object(*placement, "talk");
    const std::string* existing_flag = existing_talk == nullptr
                                           ? nullptr
                                           : string_member(
                                                 *existing_talk, "flagId"
                                             );
    if (!talkable) {
        const std::string* reply_flag = existing_talk == nullptr
            ? nullptr : string_member(*existing_talk, "replyFlagId");
        if ((existing_flag != nullptr && reads_world_flag(editable.document, *existing_flag)) ||
            (reply_flag != nullptr && reads_world_flag(editable.document, *reply_flag))) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                placement_path + ".talk",
                "remove campaign outcomes that use this conversation first"
            );
            return result;
        }
        std::vector<std::string> removed_dialogues;
        Array* moments = mutable_array(*editable.node, "moments");
        if (moments != nullptr) {
            moments->erase(
                std::remove_if(
                    moments->begin(), moments->end(), [&](const Json& value) {
                        const auto* moment =
                            std::get_if<Object>(&value.value);
                        const Object* when = moment == nullptr
                                                 ? nullptr
                                                 : object_member(*moment, "when");
                        const std::string* kind = when == nullptr
                                                      ? nullptr
                                                      : string_member(
                                                            *when, "kind"
                                                        );
                        const std::string* subject = when == nullptr
                                                         ? nullptr
                                                         : string_member(
                                                               *when,
                                                               "placementId"
                                                           );
                        if (kind == nullptr || *kind != "characterTalked" ||
                            subject == nullptr || *subject != placement_id) {
                            return false;
                        }
                        const std::string* dialogue =
                            string_member(*moment, "dialogueId");
                        if (dialogue != nullptr) {
                            removed_dialogues.push_back(*dialogue);
                        }
                        return true;
                    }
                ),
                moments->end()
            );
            if (moments->empty()) editable.node->erase("moments");
        }
        auto* root = std::get_if<Object>(&editable.document.value);
        Array* dialogues =
            root == nullptr ? nullptr : mutable_array(*root, "dialogues");
        const Json* campaign_values = nullptr;
        if (root != nullptr) {
            const auto campaigns_found = root->find("campaigns");
            if (campaigns_found != root->end()) {
                campaign_values = &campaigns_found->second;
            }
        }
        if (dialogues != nullptr) {
            for (const std::string& dialogue_id : removed_dialogues) {
                if (campaign_values != nullptr &&
                    reads_dialogue_reference(*campaign_values, dialogue_id)) {
                    continue;
                }
                dialogues->erase(
                    std::remove_if(
                        dialogues->begin(), dialogues->end(),
                        [&](const Json& value) {
                            const auto* dialogue =
                                std::get_if<Object>(&value.value);
                            const std::string* id = dialogue == nullptr
                                                        ? nullptr
                                                        : string_member(
                                                              *dialogue, "id"
                                                          );
                            return id != nullptr && *id == dialogue_id;
                        }
                    ),
                    dialogues->end()
                );
            }
        }
        placement->erase("talk");
    } else if (existing_flag == nullptr) {
        Object talk;
        talk.emplace(
            "flagId",
            Json{placement_talk_flag(campaign_id, node_id, placement_id)}
        );
        (*placement)["talk"] = Json{std::move(talk)};
    }
    finish_encounter_edit(editable, result, placement_path);
    return result;
}

SourceTextResult remove_source_placement_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string placements_path = editable.node_path + ".placements";
    if (!valid_source_key(placement_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement id must be a stable source-key string"
        );
        return result;
    }
    std::size_t placement_index = 0;
    Object* placement = find_object_by_id(
        *editable.placements, placement_id, &placement_index
    );
    if (placement == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path,
            "placement '" + std::string(placement_id) + "' was not found"
        );
        return result;
    }
    Object* removed_talk = mutable_object(*placement, "talk");
    const std::string* removed_talk_flag = removed_talk == nullptr
                                               ? nullptr
                                               : string_member(
                                                     *removed_talk, "flagId"
                                                 );
    const std::string* removed_reply_flag = removed_talk == nullptr
        ? nullptr : string_member(*removed_talk, "replyFlagId");
    if ((removed_talk_flag != nullptr && reads_world_flag(editable.document, *removed_talk_flag)) ||
        (removed_reply_flag != nullptr && reads_world_flag(editable.document, *removed_reply_flag))) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path + "[" + std::to_string(placement_index) +
                "].talk",
            "remove campaign outcomes that use this conversation first"
        );
        return result;
    }
    if (removed_talk_flag != nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            placements_path + "[" + std::to_string(placement_index) +
                "].talk",
            "remove Talk and its conversation before removing this character"
        );
        return result;
    }
    const std::string* removed_side = string_member(*placement, "side");
    if (removed_side != nullptr && *removed_side == "first") {
        bool another_ally = false;
        for (std::size_t index = 0; index < editable.placements->size();
             ++index) {
            if (index == placement_index) continue;
            const auto* other =
                std::get_if<Object>(&(*editable.placements)[index].value);
            const std::string* other_side =
                other == nullptr ? nullptr : string_member(*other, "side");
            if (other_side != nullptr && *other_side == "first") {
                another_ally = true;
                break;
            }
        }
        if (!another_ally) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                placements_path,
                "an encounter must retain at least one allied placement"
            );
            return result;
        }
    }
    editable.placements->erase(
        editable.placements->begin() +
        static_cast<std::ptrdiff_t>(placement_index)
    );
    finish_encounter_edit(editable, result, placements_path);
    return result;
}

SourceTextResult set_source_deployment_tiles_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view deployment_id,
    const std::vector<SourceMapCell>& tiles
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string deployment_path = editable.node_path + ".deployment";
    if (!valid_source_key(deployment_id)) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            deployment_path,
            "deployment id must be a stable source-key string"
        );
        return result;
    }
    if (tiles.size() > 256) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            deployment_path + ".tiles",
            "deployment region cannot contain more than 256 tiles"
        );
        return result;
    }
    std::set<std::pair<std::int64_t, std::int64_t>> unique;
    for (const SourceMapCell& tile : tiles) {
        if (tile.x < 0 || tile.y < 0 || tile.x >= editable.width ||
            tile.y >= editable.height) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                deployment_path + ".tiles",
                "deployment tile is outside its map"
            );
            return result;
        }
        if (!unique.emplace(tile.x, tile.y).second) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                deployment_path + ".tiles",
                "deployment region contains the same tile more than once"
            );
            return result;
        }
    }

    auto found = editable.node->find("deployment");
    Object* deployment = found == editable.node->end()
                             ? nullptr
                             : std::get_if<Object>(&found->second.value);
    if (found != editable.node->end() && deployment == nullptr) {
        refuse_edit(
            result,
            SourceDiagnosticCode::invalid_value,
            deployment_path,
            "expected object"
        );
        return result;
    }
    if (deployment != nullptr) {
        const std::string* existing_id = string_member(*deployment, "id");
        if (existing_id == nullptr || *existing_id != deployment_id) {
            refuse_edit(
                result,
                SourceDiagnosticCode::invalid_value,
                deployment_path + ".id",
                "deployment id does not match the encounter's existing rule"
            );
            return result;
        }
    } else if (tiles.empty()) {
        result.json = std::string(source_json);
        return result;
    } else {
        Object created;
        created.emplace("id", Json{std::string(deployment_id)});
        auto inserted = editable.node->emplace(
            "deployment", Json{std::move(created)}
        );
        deployment = std::get_if<Object>(&inserted.first->second.value);
    }

    if (tiles.empty()) {
        deployment->erase("tiles");
        if (deployment->find("capacity") == deployment->end()) {
            editable.node->erase("deployment");
        }
    } else {
        Array output_tiles;
        output_tiles.reserve(tiles.size());
        for (const SourceMapCell& tile : tiles) {
            Object output_tile;
            output_tile.emplace("x", Json{tile.x});
            output_tile.emplace("y", Json{tile.y});
            output_tiles.push_back(Json{std::move(output_tile)});
        }
        (*deployment)["tiles"] = Json{std::move(output_tiles)};
    }
    finish_encounter_edit(editable, result, deployment_path, "deployment");
    return result;
}

SourceTextResult add_source_encounter_objective_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view objective_id,
    std::string_view name,
    std::string_view kind,
    std::string_view side,
    std::string_view target_placement_id,
    std::int64_t rounds
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string objectives_path = "$.objectives";
    const std::string membership_path = editable.node_path + ".objectiveIds";
    if (!valid_source_key(objective_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "objective id must be a stable source-key string"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "objective name must contain between 1 and 160 characters"
        );
        return result;
    }
    const bool targeted = kind == "defeatTarget" || kind == "protectTarget";
    const bool survives = kind == "surviveRounds";
    if (kind != "defeatAllOpponents" && !targeted && !survives) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "objective kind is not part of the portable source vocabulary"
        );
        return result;
    }
    if (side != "first" && side != "second") {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "objective side must be 'first' or 'second'"
        );
        return result;
    }
    if ((targeted && !valid_source_key(target_placement_id)) ||
        (!targeted && !target_placement_id.empty())) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "target objectives require a portable target and other kinds must omit it"
        );
        return result;
    }
    if ((survives && (rounds < 1 || rounds > 65535)) ||
        (!survives && rounds != 0)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "surviveRounds requires 1 to 65535 rounds and other kinds must omit a count"
        );
        return result;
    }

    auto objectives_member = editable.root->find("objectives");
    Array* objectives = nullptr;
    if (objectives_member == editable.root->end()) {
        auto inserted = editable.root->emplace("objectives", Json{Array{}});
        objectives = std::get_if<Array>(&inserted.first->second.value);
    } else {
        objectives = std::get_if<Array>(&objectives_member->second.value);
    }
    if (objectives == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "expected array"
        );
        return result;
    }
    if (objectives->size() >= 100000) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "project cannot contain more than 100000 objectives"
        );
        return result;
    }
    if (find_object_by_id(*objectives, objective_id) != nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, objectives_path,
            "objective id already exists"
        );
        return result;
    }

    Array* objective_ids = mutable_array(*editable.node, "objectiveIds");
    if (objective_ids == nullptr) {
        auto inserted = editable.node->emplace("objectiveIds", Json{Array{}});
        objective_ids = std::get_if<Array>(&inserted.first->second.value);
    }
    if (objective_ids == nullptr || objective_ids->size() >= 65535) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, membership_path,
            "encounter objective membership is not writable or is full"
        );
        return result;
    }

    Object added;
    added.emplace("id", Json{std::string(objective_id)});
    added.emplace("kind", Json{std::string(kind)});
    added.emplace("name", Json{std::string(name)});
    added.emplace("side", Json{std::string(side)});
    if (targeted) {
        added.emplace(
            "targetPlacementId", Json{std::string(target_placement_id)}
        );
    }
    if (survives) added.emplace("rounds", Json{rounds});
    objectives->push_back(Json{std::move(added)});
    objective_ids->push_back(Json{std::string(objective_id)});
    finish_encounter_edit(editable, result, membership_path, "objective");
    return result;
}

SourceTextResult set_source_encounter_objectives_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    const std::vector<std::string>& objective_ids
) {
    SourceTextResult result;
    EditableEncounterDocument editable;
    if (!open_editable_encounter(
            source_json, campaign_id, node_id, editable, result
        )) {
        return result;
    }
    const std::string membership_path = editable.node_path + ".objectiveIds";
    if (objective_ids.empty()) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, membership_path,
            "an encounter must retain at least one objective"
        );
        return result;
    }
    if (objective_ids.size() > 65535) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, membership_path,
            "encounter cannot reference more than 65535 objectives"
        );
        return result;
    }
    Array* definitions = mutable_array(*editable.root, "objectives");
    std::set<std::string> unique;
    Array output;
    output.reserve(objective_ids.size());
    for (const std::string& objective_id : objective_ids) {
        if (!valid_source_key(objective_id) ||
            !unique.insert(objective_id).second) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value, membership_path,
                "objective ids must be unique stable source-key strings"
            );
            return result;
        }
        if (definitions == nullptr ||
            find_object_by_id(*definitions, objective_id) == nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value, membership_path,
                "objective '" + objective_id + "' was not found"
            );
            return result;
        }
        output.push_back(Json{objective_id});
    }
    (*editable.node)["objectiveIds"] = Json{std::move(output)};
    finish_encounter_edit(editable, result, membership_path, "objective");
    return result;
}

SourceTextResult add_source_dialogue_scene_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view dialogue_id,
    std::string_view name,
    std::string_view background_id,
    std::string_view speaker,
    std::string_view unit_type_id,
    std::string_view line_text
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    for (const auto& [value, label] : {
             std::pair{campaign_id, "campaign"},
             std::pair{node_id, "node"},
             std::pair{dialogue_id, "dialogue"},
             std::pair{unit_type_id, "unit type"},
         }) {
        if (valid_source_key(value)) continue;
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            std::string(label) + " id must be a stable source-key string"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue name must contain between 1 and 160 characters"
        );
        return result;
    }
    if (speaker.empty() || speaker.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue speaker must contain between 1 and 160 characters"
        );
        return result;
    }
    if (line_text.empty() || line_text.size() > 4096) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue text must contain between 1 and 4096 characters"
        );
        return result;
    }
    if (!background_id.empty() &&
        backdrop_index(background_id) >= backdrop_count) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue backdrop is not part of the portable art vocabulary"
        );
        return result;
    }

    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* dialogues = root == nullptr ? nullptr
                                       : mutable_array(*root, "dialogues");
    if (root != nullptr && root->find("dialogues") == root->end()) {
        auto inserted = root->emplace("dialogues", Json{Array{}});
        dialogues = std::get_if<Array>(&inserted.first->second.value);
    }
    if (dialogues == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "expected array"
        );
        return result;
    }
    if (dialogues->size() >= 100000) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "project cannot contain more than 100000 dialogues"
        );
        return result;
    }
    if (find_object_by_id(*dialogues, dialogue_id) != nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue id already exists"
        );
        return result;
    }
    Array* unit_types = mutable_array(*root, "unitTypes");
    if (unit_types == nullptr ||
        find_object_by_id(*unit_types, unit_type_id) == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.dialogues.cast.unitTypeId",
            "dialogue cast unit type was not found"
        );
        return result;
    }
    Array* campaigns = mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign '" + std::string(campaign_id) + "' was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    Object* flow = mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    std::size_t node_index = 0;
    Object* node = nodes == nullptr
                       ? nullptr
                       : find_object_by_id(*nodes, node_id, &node_index);
    const std::string node_path = campaign_path + ".flow.nodes[" +
                                  std::to_string(node_index) + "]";
    if (node == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            campaign_path + ".flow.nodes",
            "node '" + std::string(node_id) + "' was not found"
        );
        return result;
    }
    const std::string* kind = string_member(*node, "kind");
    if (kind == nullptr || (*kind != "story" && *kind != "terminal")) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, node_path,
            "new dialogue scenes must attach to a story node or ending"
        );
        return result;
    }
    Array* membership = mutable_array(*node, "dialogueIds");
    if (membership == nullptr) {
        auto inserted = node->emplace("dialogueIds", Json{Array{}});
        membership = std::get_if<Array>(&inserted.first->second.value);
    }
    if (membership == nullptr || membership->size() >= 65535) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            node_path + ".dialogueIds",
            "story dialogue membership is not writable or is full"
        );
        return result;
    }

    Object cast_entry;
    cast_entry.emplace("speaker", Json{std::string(speaker)});
    cast_entry.emplace("unitTypeId", Json{std::string(unit_type_id)});
    Array cast;
    cast.push_back(Json{std::move(cast_entry)});
    Object opening_line;
    opening_line.emplace("speaker", Json{std::string(speaker)});
    opening_line.emplace("text", Json{std::string(line_text)});
    Array lines;
    lines.push_back(Json{std::move(opening_line)});
    Object added;
    added.emplace("id", Json{std::string(dialogue_id)});
    added.emplace("name", Json{std::string(name)});
    if (!background_id.empty()) {
        added.emplace(
            "backgroundId", Json{std::string(background_id)}
        );
    }
    added.emplace("cast", Json{std::move(cast)});
    added.emplace("lines", Json{std::move(lines)});
    dialogues->push_back(Json{std::move(added)});
    membership->push_back(Json{std::string(dialogue_id)});

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    std::string detail =
        "dialogue edit would make this playable project invalid";
    if (after && !compiled.diagnostics.empty()) {
        detail += " (";
        detail += diagnostic_name(compiled.diagnostics.front().code);
        detail += ")";
    }
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value,
        node_path + ".dialogueIds", std::move(detail)
    );
    return result;
}

SourceTextResult add_source_placement_talk_dialogue_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view placement_id,
    std::string_view name,
    std::string_view background_id,
    std::string_view speaker,
    std::string_view line_text
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    for (const auto& [value, label] : {
             std::pair{campaign_id, "campaign"},
             std::pair{node_id, "node"},
             std::pair{placement_id, "placement"},
         }) {
        if (valid_source_key(value)) continue;
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            std::string(label) + " id must be a stable source-key string"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue name must contain between 1 and 160 characters"
        );
        return result;
    }
    if (speaker.empty() || speaker.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue speaker must contain between 1 and 160 characters"
        );
        return result;
    }
    if (line_text.empty() || line_text.size() > 4096) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue text must contain between 1 and 4096 characters"
        );
        return result;
    }
    if (!background_id.empty() &&
        backdrop_index(background_id) >= backdrop_count) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.dialogues",
            "dialogue backdrop is not part of the portable art vocabulary"
        );
        return result;
    }

    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* dialogues = root == nullptr
                           ? nullptr
                           : mutable_array(*root, "dialogues");
    if (root != nullptr && root->find("dialogues") == root->end()) {
        auto inserted = root->emplace("dialogues", Json{Array{}});
        dialogues = std::get_if<Array>(&inserted.first->second.value);
    }
    Array* campaigns = root == nullptr
                           ? nullptr
                           : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    Object* flow = campaign == nullptr
                       ? nullptr
                       : mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    std::size_t node_index = 0;
    Object* node = nodes == nullptr
                       ? nullptr
                       : find_object_by_id(*nodes, node_id, &node_index);
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    const std::string node_path = campaign_path + ".flow.nodes[" +
                                  std::to_string(node_index) + "]";
    const std::string* node_kind =
        node == nullptr ? nullptr : string_member(*node, "kind");
    Array* placements =
        node == nullptr ? nullptr : mutable_array(*node, "placements");
    std::size_t placement_index = 0;
    Object* placement = placements == nullptr
                            ? nullptr
                            : find_object_by_id(
                                  *placements, placement_id, &placement_index
                              );
    if (dialogues == nullptr || campaign == nullptr || node == nullptr ||
        node_kind == nullptr || *node_kind != "encounter" ||
        placement == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, node_path,
            "Talk conversation needs an existing campaign battle character"
        );
        return result;
    }
    Object* talk = mutable_object(*placement, "talk");
    const std::string* talk_flag =
        talk == nullptr ? nullptr : string_member(*talk, "flagId");
    const std::string* unit_type_id = string_member(*placement, "unitTypeId");
    if (talk_flag == nullptr || talk_flag->empty()) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            node_path + ".placements[" +
                std::to_string(placement_index) + "].talk",
            "make this opposing character talkable before writing its conversation"
        );
        return result;
    }
    Array* unit_types = mutable_array(*root, "unitTypes");
    if (unit_type_id == nullptr || unit_types == nullptr ||
        find_object_by_id(*unit_types, *unit_type_id) == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            node_path + ".placements[" +
                std::to_string(placement_index) + "].unitTypeId",
            "Talk conversation character art was not found"
        );
        return result;
    }

    Array* moments = mutable_array(*node, "moments");
    if (moments == nullptr) {
        auto inserted = node->emplace("moments", Json{Array{}});
        moments = std::get_if<Array>(&inserted.first->second.value);
    }
    if (moments == nullptr || moments->size() >= 32) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            node_path + ".moments",
            "battle cannot contain more Talk conversations"
        );
        return result;
    }
    for (const Json& value : *moments) {
        const auto* moment = std::get_if<Object>(&value.value);
        const Json* when_value = nullptr;
        if (moment != nullptr) {
            const auto when_found = moment->find("when");
            if (when_found != moment->end()) when_value = &when_found->second;
        }
        const Object* when = when_value == nullptr
                                 ? nullptr
                                 : std::get_if<Object>(&when_value->value);
        const std::string* kind =
            when == nullptr ? nullptr : string_member(*when, "kind");
        const std::string* subject = when == nullptr
                                         ? nullptr
                                         : string_member(*when, "placementId");
        if (kind != nullptr && *kind == "characterTalked" &&
            subject != nullptr && *subject == placement_id) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                node_path + ".moments",
                "this Talk choice already has a conversation"
            );
            return result;
        }
    }

    const std::string owner = std::string(campaign_id) + "/" +
                              std::string(node_id) + "/" +
                              std::string(placement_id);
    const std::string dialogue_id = "talk_scene_" + std::to_string(
        core::stable_content_id_v1(owner + "/dialogue")
    );
    const std::string moment_id = "talk_moment_" + std::to_string(
        core::stable_content_id_v1(owner + "/moment")
    );
    if (find_object_by_id(*dialogues, dialogue_id) != nullptr ||
        find_object_by_id(*moments, moment_id) != nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            node_path + ".moments",
            "generated Talk conversation identity already exists"
        );
        return result;
    }

    Object cast_entry;
    cast_entry.emplace("speaker", Json{std::string(speaker)});
    cast_entry.emplace("unitTypeId", Json{*unit_type_id});
    Object opening_line;
    opening_line.emplace("speaker", Json{std::string(speaker)});
    opening_line.emplace("text", Json{std::string(line_text)});
    Object added_dialogue;
    added_dialogue.emplace("id", Json{dialogue_id});
    added_dialogue.emplace("name", Json{std::string(name)});
    if (!background_id.empty()) {
        added_dialogue.emplace(
            "backgroundId", Json{std::string(background_id)}
        );
    }
    added_dialogue.emplace("cast", Json{Array{Json{std::move(cast_entry)}}});
    added_dialogue.emplace("lines", Json{Array{Json{std::move(opening_line)}}});
    dialogues->push_back(Json{std::move(added_dialogue)});

    Object when;
    when.emplace("kind", Json{std::string{"characterTalked"}});
    when.emplace("placementId", Json{std::string(placement_id)});
    Object added_moment;
    added_moment.emplace("id", Json{moment_id});
    added_moment.emplace("when", Json{std::move(when)});
    added_moment.emplace("dialogueId", Json{dialogue_id});
    moments->push_back(Json{std::move(added_moment)});

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value,
        node_path + ".moments",
        "Talk conversation would make this playable project invalid"
    );
    return result;
}

SourceTextResult update_source_dialogue_line_json(
    std::string_view source_json,
    std::string_view dialogue_id,
    std::int64_t line_index,
    std::string_view speaker,
    std::string_view line_text
) {
    SourceTextResult result;
    EditableDialogueDocument editable;
    if (!open_editable_dialogue(
            source_json, dialogue_id, editable, result
        )) {
        return result;
    }
    if (line_index < 0 || static_cast<std::uint64_t>(line_index) >=
                              editable.lines->size()) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines", "dialogue line index is out of range"
        );
        return result;
    }
    const auto safe_index = static_cast<std::size_t>(line_index);
    const std::string line_path = editable.path + ".lines[" +
                                  std::to_string(safe_index) + "]";
    if (!dialogue_line_text_is_valid(
            speaker, line_text, line_path, result
        )) {
        return result;
    }
    auto* line = std::get_if<Object>(
        &(*editable.lines)[safe_index].value
    );
    if (line == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            line_path, "expected object"
        );
        return result;
    }
    (*line)["speaker"] = Json{std::string(speaker)};
    (*line)["text"] = Json{std::string(line_text)};
    finish_dialogue_edit(editable, result);
    return result;
}

SourceTextResult insert_source_dialogue_line_json(
    std::string_view source_json,
    std::string_view dialogue_id,
    std::int64_t after_line_index,
    std::string_view speaker,
    std::string_view line_text
) {
    SourceTextResult result;
    EditableDialogueDocument editable;
    if (!open_editable_dialogue(
            source_json, dialogue_id, editable, result
        )) {
        return result;
    }
    if (editable.lines->size() >= 4096) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines",
            "a dialogue scene cannot contain more than 4096 lines"
        );
        return result;
    }
    if (after_line_index < -1 ||
        (after_line_index >= 0 &&
         static_cast<std::uint64_t>(after_line_index) >=
             editable.lines->size())) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines",
            "dialogue insertion point is out of range"
        );
        return result;
    }
    const std::size_t insertion =
        static_cast<std::size_t>(after_line_index + 1);
    const std::string line_path = editable.path + ".lines[" +
                                  std::to_string(insertion) + "]";
    if (!dialogue_line_text_is_valid(
            speaker, line_text, line_path, result
        )) {
        return result;
    }
    Object line;
    line.emplace("speaker", Json{std::string(speaker)});
    line.emplace("text", Json{std::string(line_text)});
    editable.lines->insert(
        editable.lines->begin() + static_cast<std::ptrdiff_t>(insertion),
        Json{std::move(line)}
    );
    remap_dialogue_line_translations(*editable.root, dialogue_id,
        [insertion](std::size_t index) { return index >= insertion ? index + 1 : index; });
    finish_dialogue_edit(editable, result);
    return result;
}

SourceTextResult remove_source_dialogue_line_json(
    std::string_view source_json,
    std::string_view dialogue_id,
    std::int64_t line_index
) {
    SourceTextResult result;
    EditableDialogueDocument editable;
    if (!open_editable_dialogue(
            source_json, dialogue_id, editable, result
        )) {
        return result;
    }
    if (line_index < 0 || static_cast<std::uint64_t>(line_index) >=
                              editable.lines->size()) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines", "dialogue line index is out of range"
        );
        return result;
    }
    if (editable.lines->size() <= 1) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines",
            "a dialogue scene must retain at least one line"
        );
        return result;
    }
    editable.lines->erase(
        editable.lines->begin() + static_cast<std::ptrdiff_t>(line_index)
    );
    const auto removed = static_cast<std::size_t>(line_index);
    remap_dialogue_line_translations(*editable.root, dialogue_id,
        [removed](std::size_t index) -> std::optional<std::size_t> {
            if (index == removed) return std::nullopt;
            return index > removed ? index - 1 : index;
        });
    finish_dialogue_edit(editable, result);
    return result;
}

SourceTextResult move_source_dialogue_line_json(
    std::string_view source_json,
    std::string_view dialogue_id,
    std::int64_t line_index,
    std::int64_t new_index
) {
    SourceTextResult result;
    EditableDialogueDocument editable;
    if (!open_editable_dialogue(
            source_json, dialogue_id, editable, result
        )) {
        return result;
    }
    const auto line_count =
        static_cast<std::uint64_t>(editable.lines->size());
    if (line_index < 0 || new_index < 0 ||
        static_cast<std::uint64_t>(line_index) >= line_count ||
        static_cast<std::uint64_t>(new_index) >= line_count) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines", "dialogue line index is out of range"
        );
        return result;
    }
    if (line_index == new_index) {
        result.json = std::string(source_json);
        return result;
    }
    const auto old_position = static_cast<std::size_t>(line_index);
    const auto new_position = static_cast<std::size_t>(new_index);
    Json moved = std::move((*editable.lines)[old_position]);
    editable.lines->erase(
        editable.lines->begin() + static_cast<std::ptrdiff_t>(old_position)
    );
    editable.lines->insert(
        editable.lines->begin() + static_cast<std::ptrdiff_t>(new_position),
        std::move(moved)
    );
    remap_dialogue_line_translations(*editable.root, dialogue_id,
        [old_position, new_position](std::size_t index) {
            if (index == old_position) return new_position;
            if (old_position < index && index <= new_position) return index - 1;
            if (new_position <= index && index < old_position) return index + 1;
            return index;
        });
    finish_dialogue_edit(editable, result);
    return result;
}

SourceTextResult set_source_dialogue_line_character_json(
    std::string_view source_json,
    std::string_view dialogue_id,
    std::int64_t line_index,
    std::string_view speaker,
    std::string_view unit_type_id,
    std::string_view line_text
) {
    SourceTextResult result;
    EditableDialogueDocument editable;
    if (!open_editable_dialogue(
            source_json, dialogue_id, editable, result
        )) {
        return result;
    }
    if (line_index < 0 || static_cast<std::uint64_t>(line_index) >=
                              editable.lines->size()) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".lines", "dialogue line index is out of range"
        );
        return result;
    }
    const auto safe_index = static_cast<std::size_t>(line_index);
    const std::string line_path = editable.path + ".lines[" +
                                  std::to_string(safe_index) + "]";
    if (!dialogue_line_text_is_valid(
            speaker, line_text, line_path, result
        )) {
        return result;
    }
    if (!unit_type_id.empty()) {
        if (!valid_source_key(unit_type_id)) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                editable.path + ".cast.unitTypeId",
                "unit type id must be a stable source-key string"
            );
            return result;
        }
        Array* unit_types = editable.root == nullptr
                                ? nullptr
                                : mutable_array(*editable.root, "unitTypes");
        if (unit_types == nullptr ||
            find_object_by_id(*unit_types, unit_type_id) == nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                editable.path + ".cast.unitTypeId",
                "dialogue cast unit type was not found"
            );
            return result;
        }
    }
    auto* line = std::get_if<Object>(
        &(*editable.lines)[safe_index].value
    );
    if (line == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            line_path, "expected object"
        );
        return result;
    }
    const std::string* old_value = string_member(*line, "speaker");
    const std::string old_speaker = old_value == nullptr ? "" : *old_value;
    (*line)["speaker"] = Json{std::string(speaker)};
    (*line)["text"] = Json{std::string(line_text)};

    Array* cast = mutable_array(*editable.dialogue, "cast");
    if (cast == nullptr &&
        editable.dialogue->find("cast") == editable.dialogue->end()) {
        auto inserted = editable.dialogue->emplace("cast", Json{Array{}});
        cast = std::get_if<Array>(&inserted.first->second.value);
    }
    if (cast == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".cast", "expected array"
        );
        return result;
    }
    auto cast_speaker = [](Json& value) -> std::string* {
        auto* entry = std::get_if<Object>(&value.value);
        if (entry == nullptr) return nullptr;
        const auto found = entry->find("speaker");
        if (found == entry->end()) return nullptr;
        return std::get_if<std::string>(&found->second.value);
    };
    auto matching_cast = [&](std::string_view name) {
        return std::find_if(
            cast->begin(), cast->end(),
            [&](Json& value) {
                const std::string* candidate = cast_speaker(value);
                return candidate != nullptr && *candidate == name;
            }
        );
    };

    if (!old_speaker.empty() && old_speaker != speaker) {
        const bool old_speaker_remains = std::any_of(
            editable.lines->begin(), editable.lines->end(),
            [&](const Json& value) {
                const auto* candidate = std::get_if<Object>(&value.value);
                const std::string* name = candidate == nullptr
                                              ? nullptr
                                              : string_member(
                                                    *candidate, "speaker"
                                                );
                return name != nullptr && *name == old_speaker;
            }
        );
        if (!old_speaker_remains) {
            const auto abandoned = matching_cast(old_speaker);
            if (abandoned != cast->end()) cast->erase(abandoned);
        }
    }

    auto selected = matching_cast(speaker);
    if (unit_type_id.empty()) {
        if (selected != cast->end()) cast->erase(selected);
    } else if (selected != cast->end()) {
        auto* entry = std::get_if<Object>(&selected->value);
        (*entry)["unitTypeId"] = Json{std::string(unit_type_id)};
    } else {
        if (cast->size() >= 255) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                editable.path + ".cast",
                "a scene may cast at most 255 speakers"
            );
            return result;
        }
        Object entry;
        entry.emplace("speaker", Json{std::string(speaker)});
        entry.emplace("unitTypeId", Json{std::string(unit_type_id)});
        cast->push_back(Json{std::move(entry)});
    }

    finish_dialogue_edit(editable, result);
    return result;
}

SourceTextResult set_source_dialogue_backdrop_json(
    std::string_view source_json,
    std::string_view dialogue_id,
    std::string_view background_id
) {
    SourceTextResult result;
    EditableDialogueDocument editable;
    if (!open_editable_dialogue(
            source_json, dialogue_id, editable, result
        )) {
        return result;
    }
    if (!background_id.empty() &&
        backdrop_index(background_id) >= backdrop_count) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            editable.path + ".backgroundId",
            "not a backdrop the art library offers"
        );
        return result;
    }
    if (background_id.empty()) {
        editable.dialogue->erase("backgroundId");
    } else {
        (*editable.dialogue)["backgroundId"] =
            Json{std::string(background_id)};
    }
    finish_dialogue_edit(editable, result);
    return result;
}

SourceTextResult add_source_unit_type_from_template_json(
    std::string_view source_json,
    std::string_view template_unit_type_id,
    std::string_view unit_type_id,
    std::string_view name
) {
    SourceTextResult result;
    if (!valid_source_key(template_unit_type_id) ||
        !valid_source_key(unit_type_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "template and new role identities must be stable source-key "
            "strings"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.unitTypes.name",
            "role name must contain between 1 and 160 characters"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* unit_types =
        root == nullptr ? nullptr : mutable_array(*root, "unitTypes");
    Object* role = unit_types == nullptr
                       ? nullptr
                       : find_object_by_id(
                             *unit_types, template_unit_type_id
                         );
    if (role == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "role template was not found"
        );
        return result;
    }
    if (find_object_by_id(*unit_types, unit_type_id) != nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "role id already exists"
        );
        return result;
    }
    if (unit_types->size() >= 100000) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "project cannot contain more than 100000 roles"
        );
        return result;
    }
    Object copied = *role;
    const StableId template_id = core::stable_content_id_v1(template_unit_type_id);
    for (const UnitType& unit : before.source.unit_types) {
        if (unit.id == template_id) {
            copied["characterArchetypeId"] = Json{std::string(
                character_archetype_ids[resolved_archetype(before.source, unit)]
            )};
            break;
        }
    }
    copied["id"] = Json{std::string(unit_type_id)};
    copied["name"] = Json{std::string(name)};
    unit_types->push_back(Json{std::move(copied)});

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
        "new role would make this playable project invalid"
    );
    return result;
}

SourceTextResult add_source_role_from_template_json(
    std::string_view source_json,
    std::string_view template_unit_type_id,
    std::string_view unit_type_id,
    std::string_view class_id,
    std::string_view name
) {
    SourceTextResult result;
    if (!valid_source_key(class_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.classes",
            "new role baseline identity must be a stable source-key string"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    const SourceTextResult role_added =
        add_source_unit_type_from_template_json(
            source_json, template_unit_type_id, unit_type_id, name
        );
    if (!role_added) return role_added;

    Json document;
    try {
        document = JsonParser(role_added.json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* unit_types =
        root == nullptr ? nullptr : mutable_array(*root, "unitTypes");
    Array* classes = root == nullptr ? nullptr : mutable_array(*root, "classes");
    Object* role = unit_types == nullptr
                       ? nullptr
                       : find_object_by_id(*unit_types, unit_type_id);
    if (role == nullptr || classes == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "copied role or class library is not writable"
        );
        return result;
    }
    if (find_object_by_id(*classes, class_id) != nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.classes",
            "role baseline id already exists"
        );
        return result;
    }
    const auto role_class = role->find("classId");
    const auto* template_class_id =
        role_class == role->end()
            ? nullptr
            : std::get_if<std::string>(&role_class->second.value);
    Object* template_class =
        template_class_id == nullptr
            ? nullptr
            : find_object_by_id(*classes, *template_class_id);
    if (template_class == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.classes",
            "role template baseline was not found"
        );
        return result;
    }
    if (classes->size() >= 100000) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.classes",
            "project cannot contain more than 100000 role baselines"
        );
        return result;
    }
    Object copied_class = *template_class;
    copied_class["id"] = Json{std::string(class_id)};
    copied_class["name"] = Json{std::string(name)};
    classes->push_back(Json{std::move(copied_class)});
    (*role)["classId"] = Json{std::string(class_id)};

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
        "new role baseline would make this playable project invalid"
    );
    return result;
}

SourceTextResult add_source_campaign_member_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view join_node_id,
    std::string_view member_id,
    std::string_view name,
    std::string_view unit_type_id
) {
    SourceTextResult result;
    if (!valid_source_key(campaign_id) ||
        (!join_node_id.empty() && !valid_source_key(join_node_id)) ||
        !valid_source_key(member_id) || !valid_source_key(unit_type_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign, chapter, member, and unit type identities must be "
            "stable source-key strings"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.campaigns.roster.name",
            "character name must contain between 1 and 160 characters"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign '" + std::string(campaign_id) + "' was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    Array* unit_types =
        root == nullptr ? nullptr : mutable_array(*root, "unitTypes");
    if (unit_types == nullptr ||
        find_object_by_id(*unit_types, unit_type_id) == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            campaign_path + ".roster.unitTypeId",
            "character unit type was not found"
        );
        return result;
    }
    Array* roster = mutable_array(*campaign, "roster");
    if (roster == nullptr && campaign->find("roster") == campaign->end()) {
        auto inserted = campaign->emplace("roster", Json{Array{}});
        roster = std::get_if<Array>(&inserted.first->second.value);
    }
    Object* flow = mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    if (roster == nullptr || nodes == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, campaign_path,
            "campaign roster or flow is not writable"
        );
        return result;
    }
    if (find_object_by_id(*roster, member_id) != nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            campaign_path + ".roster", "character id already exists"
        );
        return result;
    }
    for (std::size_t node_index = 0; node_index < nodes->size(); ++node_index) {
        auto* node = std::get_if<Object>(&(*nodes)[node_index].value);
        Array* recruits =
            node == nullptr ? nullptr : mutable_array(*node, "recruits");
        if (recruits != nullptr &&
            find_object_by_id(*recruits, member_id) != nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                campaign_path + ".flow.nodes[" +
                    std::to_string(node_index) + "].recruits",
                "character id already exists"
            );
            return result;
        }
    }

    Array* destination = roster;
    std::string destination_path = campaign_path + ".roster";
    std::size_t limit = 512;
    if (!join_node_id.empty()) {
        std::size_t node_index = 0;
        Object* node = find_object_by_id(*nodes, join_node_id, &node_index);
        if (node == nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                campaign_path + ".flow.nodes",
                "join chapter was not found"
            );
            return result;
        }
        destination = mutable_array(*node, "recruits");
        if (destination == nullptr &&
            node->find("recruits") == node->end()) {
            auto inserted = node->emplace("recruits", Json{Array{}});
            destination = std::get_if<Array>(&inserted.first->second.value);
        }
        destination_path = campaign_path + ".flow.nodes[" +
                           std::to_string(node_index) + "].recruits";
        limit = 64;
    }
    if (destination == nullptr || destination->size() >= limit) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, destination_path,
            "character list is not writable or is full"
        );
        return result;
    }
    Object member;
    member.emplace("id", Json{std::string(member_id)});
    member.emplace("name", Json{std::string(name)});
    member.emplace("unitTypeId", Json{std::string(unit_type_id)});
    destination->push_back(Json{std::move(member)});

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, destination_path,
        "character edit would make this playable project invalid"
    );
    return result;
}

SourceTextResult rename_source_campaign_member_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view member_id,
    std::string_view name
) {
    SourceTextResult result;
    if (!valid_source_key(campaign_id) || !valid_source_key(member_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign and member identities must be stable source-key strings"
        );
        return result;
    }
    if (name.empty() || name.size() > 160) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.campaigns.roster.name",
            "character name must contain between 1 and 160 characters"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    Object* member = nullptr;
    std::string member_path = campaign_path + ".roster";
    Array* roster = mutable_array(*campaign, "roster");
    if (roster != nullptr) member = find_object_by_id(*roster, member_id);
    Object* flow = mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    for (std::size_t node_index = 0;
         member == nullptr && nodes != nullptr && node_index < nodes->size();
         ++node_index) {
        auto* node = std::get_if<Object>(&(*nodes)[node_index].value);
        Array* recruits =
            node == nullptr ? nullptr : mutable_array(*node, "recruits");
        if (recruits == nullptr) continue;
        member = find_object_by_id(*recruits, member_id);
        if (member != nullptr) {
            member_path = campaign_path + ".flow.nodes[" +
                          std::to_string(node_index) + "].recruits";
        }
    }
    if (member == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, member_path,
            "character was not found"
        );
        return result;
    }
    (*member)["name"] = Json{std::string(name)};
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, member_path,
        "character edit would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_campaign_member_player_nameable_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view member_id,
    bool player_nameable
) {
    SourceTextResult result;
    if (!valid_source_key(campaign_id) || !valid_source_key(member_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign and member identities must be stable source-key strings"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    Object* member = nullptr;
    std::string member_path = campaign_path + ".roster";
    Array* roster = mutable_array(*campaign, "roster");
    if (roster != nullptr) member = find_object_by_id(*roster, member_id);
    Object* flow = mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    for (std::size_t node_index = 0;
         member == nullptr && nodes != nullptr && node_index < nodes->size();
         ++node_index) {
        auto* node = std::get_if<Object>(&(*nodes)[node_index].value);
        Array* recruits =
            node == nullptr ? nullptr : mutable_array(*node, "recruits");
        if (recruits == nullptr) continue;
        member = find_object_by_id(*recruits, member_id);
        if (member != nullptr) {
            member_path = campaign_path + ".flow.nodes[" +
                          std::to_string(node_index) + "].recruits";
        }
    }
    if (member == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, member_path,
            "character was not found"
        );
        return result;
    }
    if (player_nameable) {
        (*member)["playerNameable"] = Json{true};
    } else {
        member->erase("playerNameable");
    }
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, member_path,
        "character edit would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_campaign_member_rules_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view member_id,
    std::string_view rules_json
) {
    SourceTextResult result;
    if (!valid_source_key(campaign_id) || !valid_source_key(member_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign and member identities must be stable source-key strings"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    Object* member = nullptr;
    std::string member_path = campaign_path + ".roster";
    Array* roster = mutable_array(*campaign, "roster");
    if (roster != nullptr) member = find_object_by_id(*roster, member_id);
    Object* flow = mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    for (std::size_t node_index = 0;
         member == nullptr && nodes != nullptr && node_index < nodes->size();
         ++node_index) {
        auto* node = std::get_if<Object>(&(*nodes)[node_index].value);
        Array* recruits =
            node == nullptr ? nullptr : mutable_array(*node, "recruits");
        if (recruits == nullptr) continue;
        member = find_object_by_id(*recruits, member_id);
        if (member != nullptr) {
            member_path = campaign_path + ".flow.nodes[" +
                          std::to_string(node_index) + "].recruits";
        }
    }
    if (member == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, member_path,
            "character was not found"
        );
        return result;
    }
    Json requested;
    try { requested = JsonParser(rules_json).parse(); }
    catch (const JsonError&) {
        refuse_edit(result, SourceDiagnosticCode::invalid_json, member_path, "character rules must be JSON");
        return result;
    }
    const auto* fields = std::get_if<Object>(&requested.value);
    if (fields == nullptr) {
        refuse_edit(result, SourceDiagnosticCode::invalid_value, member_path, "character rules must be an object");
        return result;
    }
    for (const auto& entry : *fields) {
        if (entry.first != "weaponAffinityTypeIds" && entry.first != "startingWeaponIds" && entry.first != "defeatPolicy" && entry.first != "carryCapacity" &&
            entry.first != "startingLevel" && entry.first != "fixedStartingStats") {
            refuse_edit(result, SourceDiagnosticCode::invalid_value, member_path, "unknown character rule");
            return result;
        }
    }
    for (const char* key : {"weaponAffinityTypeIds", "startingWeaponIds", "defeatPolicy", "carryCapacity",
                            "startingLevel", "fixedStartingStats"}) {
        const auto value = fields->find(key);
        if (value == fields->end()) member->erase(key);
        else (*member)[key] = value->second;
    }
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, member_path,
        "character edit would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_campaign_member_modifier_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view member_id,
    std::string_view modifier,
    std::int64_t value
) {
    SourceTextResult result;
    if (!valid_source_key(campaign_id) || !valid_source_key(member_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign and member identities must be stable source-key strings"
        );
        return result;
    }
    constexpr std::array<std::string_view, specific_stat_count> stat_names{
        "health", "strength", "defense", "resistance", "movement",
        "actionPoints", "skill", "luck", "evasion", "magic", "speed",
    };
    const bool is_range = modifier == "rangeBonus";
    const bool is_stat =
        std::find(stat_names.begin(), stat_names.end(), modifier) !=
        stat_names.end();
    if (!is_range && !is_stat) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.campaigns.roster.specificity",
            "character modifier must name a portable stat or rangeBonus"
        );
        return result;
    }
    if ((is_range && (value < 0 || value > 32)) ||
        (is_stat && (value < -32767 || value > 32767))) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.campaigns.roster.specificity",
            is_range ? "range bonus must be between 0 and 32"
                     : "stat adjustment must be between -32767 and 32767"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    Object* member = nullptr;
    std::string member_path = campaign_path + ".roster";
    Array* roster = mutable_array(*campaign, "roster");
    if (roster != nullptr) member = find_object_by_id(*roster, member_id);
    Object* flow = mutable_object(*campaign, "flow");
    Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    for (std::size_t node_index = 0;
         member == nullptr && nodes != nullptr && node_index < nodes->size();
         ++node_index) {
        auto* node = std::get_if<Object>(&(*nodes)[node_index].value);
        Array* recruits =
            node == nullptr ? nullptr : mutable_array(*node, "recruits");
        if (recruits == nullptr) continue;
        member = find_object_by_id(*recruits, member_id);
        if (member != nullptr) {
            member_path = campaign_path + ".flow.nodes[" +
                          std::to_string(node_index) + "].recruits";
        }
    }
    if (member == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, member_path,
            "character was not found"
        );
        return result;
    }

    Object* specificity = mutable_object(*member, "specificity");
    if (value != 0 && specificity == nullptr &&
        member->find("specificity") == member->end()) {
        auto inserted = member->emplace("specificity", Json{Object{}});
        specificity = std::get_if<Object>(&inserted.first->second.value);
    }
    if (specificity == nullptr) {
        if (value == 0) {
            result.json = std::string(source_json);
            return result;
        }
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            member_path + ".specificity",
            "character specificity is not writable"
        );
        return result;
    }

    if (is_range) {
        if (value == 0) {
            specificity->erase("rangeBonus");
        } else {
            (*specificity)["rangeBonus"] = Json{value};
        }
    } else {
        Object* stats = mutable_object(*specificity, "stats");
        if (value != 0 && stats == nullptr &&
            specificity->find("stats") == specificity->end()) {
            auto inserted = specificity->emplace("stats", Json{Object{}});
            stats = std::get_if<Object>(&inserted.first->second.value);
        }
        if (stats == nullptr && value != 0) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                member_path + ".specificity.stats",
                "character stat adjustments are not writable"
            );
            return result;
        }
        if (stats != nullptr) {
            if (value == 0) {
                stats->erase(std::string(modifier));
            } else {
                (*stats)[std::string(modifier)] = Json{value};
            }
            if (stats->empty()) specificity->erase("stats");
        }
    }
    if (specificity->empty()) member->erase("specificity");

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value,
        member_path + ".specificity",
        "character modifier would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_campaign_grant_json(
    std::string_view source_json,
    std::string_view campaign_id,
    std::string_view node_id,
    std::string_view kind,
    std::string_view asset_id,
    std::int64_t quantity
) {
    SourceTextResult result;
    if (!valid_source_key(campaign_id) ||
        (!node_id.empty() && !valid_source_key(node_id)) ||
        !valid_source_key(asset_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign, chapter, and supply identities must be stable "
            "source-key strings"
        );
        return result;
    }
    const bool is_item = kind == "item";
    const bool is_weapon = kind == "weapon";
    if (!is_item && !is_weapon) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.campaigns.startingStore",
            "campaign supply kind must be item or weapon"
        );
        return result;
    }
    if (quantity < 0 || quantity > 65535) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.campaigns.startingStore.quantity",
            "campaign supply quantity must be between 0 and 65535"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* campaigns =
        root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    std::size_t campaign_index = 0;
    Object* campaign = campaigns == nullptr
                           ? nullptr
                           : find_object_by_id(
                                 *campaigns, campaign_id, &campaign_index
                             );
    if (campaign == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.campaigns",
            "campaign was not found"
        );
        return result;
    }
    const std::string campaign_path =
        "$.campaigns[" + std::to_string(campaign_index) + "]";
    const std::string collection_name = is_item ? "items" : "weapons";
    Array* assets = root == nullptr
                        ? nullptr
                        : mutable_array(*root, collection_name);
    if (assets == nullptr || find_object_by_id(*assets, asset_id) == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            campaign_path + (node_id.empty() ? ".startingStore" : ".flow.nodes.grants"),
            "campaign supply was not found in the project's " +
                collection_name
        );
        return result;
    }

    Object* owner = campaign;
    std::string field = "startingStore";
    std::string grant_path = campaign_path + ".startingStore";
    std::size_t limit = 256;
    if (!node_id.empty()) {
        Object* flow = mutable_object(*campaign, "flow");
        Array* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
        std::size_t node_index = 0;
        owner = nodes == nullptr
                    ? nullptr
                    : find_object_by_id(*nodes, node_id, &node_index);
        if (owner == nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                campaign_path + ".flow.nodes",
                "reward chapter was not found"
            );
            return result;
        }
        field = "grants";
        grant_path = campaign_path + ".flow.nodes[" +
                     std::to_string(node_index) + "].grants";
        limit = 64;
    }
    Array* grants = mutable_array(*owner, field);
    const std::string identity_field = is_item ? "itemId" : "weaponId";
    auto matching = grants == nullptr
                        ? Array::iterator{}
                        : std::find_if(
                              grants->begin(), grants->end(),
                              [&](Json& value) {
                                  auto* grant = std::get_if<Object>(&value.value);
                                  const std::string* identity =
                                      grant == nullptr
                                          ? nullptr
                                          : string_member(
                                                *grant, identity_field
                                            );
                                  return identity != nullptr &&
                                         *identity == asset_id;
                              }
                          );
    if (quantity == 0) {
        if (grants == nullptr || matching == grants->end()) {
            result.json = std::string(source_json);
            return result;
        }
        grants->erase(matching);
        if (grants->empty()) owner->erase(field);
    } else if (grants != nullptr && matching != grants->end()) {
        auto* grant = std::get_if<Object>(&matching->value);
        if (grant == nullptr) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value, grant_path,
                "campaign supply list is not writable"
            );
            return result;
        }
        (*grant)["quantity"] = Json{quantity};
    } else {
        if (grants == nullptr && owner->find(field) == owner->end()) {
            auto inserted = owner->emplace(field, Json{Array{}});
            grants = std::get_if<Array>(&inserted.first->second.value);
        }
        if (grants == nullptr || grants->size() >= limit) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value, grant_path,
                "campaign supply list is not writable or is full"
            );
            return result;
        }
        Object grant;
        grant.emplace(identity_field, Json{std::string(asset_id)});
        grant.emplace("quantity", Json{quantity});
        grants->push_back(Json{std::move(grant)});
    }

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value, grant_path,
        "campaign supply edit would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_project_presentation_json(
    std::string_view source_json,
    std::string_view field,
    std::string_view value
) {
    SourceTextResult result;
    const bool theme = field == "themeId";
    const bool style = field == "characterStyleId";
    const bool figure = field == "characterFigureId";
    if (!theme && !style && !figure) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$",
            "presentation field must name the world theme, character style, "
            "or default figure"
        );
        return result;
    }
    const bool known =
        value.empty() || (theme && theme_index(value) < theme_count) ||
        (style && character_style_index(value) < character_style_count) ||
        (figure && character_figure_index(value) < character_figure_count);
    if (!known) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$." + std::string(field),
            "presentation choice is not in the shared art-library menu"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    if (root == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$",
            "project root is not writable"
        );
        return result;
    }
    if (value.empty()) {
        root->erase(std::string(field));
    } else {
        (*root)[std::string(field)] = Json{std::string(value)};
    }
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value,
        "$." + std::string(field),
        "presentation edit would make this playable project invalid"
    );
    return result;
}

SourceTextResult set_source_unit_type_kit_entry_json(
    std::string_view source_json,
    std::string_view unit_type_id,
    std::string_view kind,
    std::string_view asset_id,
    bool included
) {
    SourceTextResult result;
    if (!valid_source_key(unit_type_id) || !valid_source_key(asset_id)) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "role and loadout identities must be stable source-key strings"
        );
        return result;
    }
    std::string collection;
    std::string field;
    if (kind == "weapon") {
        collection = "weapons";
        field = "startingWeaponIds";
    } else if (kind == "item") {
        collection = "items";
        field = "startingItemIds";
    } else if (kind == "ability") {
        collection = "abilities";
        field = "abilityIds";
    } else {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "role loadout kind must be weapon, item, or ability"
        );
        return result;
    }
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) {
        result.diagnostics = before.diagnostics;
        return result;
    }
    Json document;
    try {
        document = JsonParser(source_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_json, "$",
            "JSON parse error at byte " + std::to_string(error.offset()) +
                ": " + error.what()
        );
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    Array* unit_types =
        root == nullptr ? nullptr : mutable_array(*root, "unitTypes");
    std::size_t unit_index = 0;
    Object* unit = unit_types == nullptr
                       ? nullptr
                       : find_object_by_id(
                             *unit_types, unit_type_id, &unit_index
                         );
    if (unit == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value, "$.unitTypes",
            "role was not found"
        );
        return result;
    }
    Array* assets = root == nullptr
                        ? nullptr
                        : mutable_array(*root, collection);
    if (assets == nullptr || find_object_by_id(*assets, asset_id) == nullptr) {
        refuse_edit(
            result, SourceDiagnosticCode::invalid_value,
            "$.unitTypes[" + std::to_string(unit_index) + "]." + field,
            "loadout choice was not found in the project's " + collection
        );
        return result;
    }
    Array* entries = mutable_array(*unit, field);
    auto matching = entries == nullptr
                        ? Array::iterator{}
                        : std::find_if(
                              entries->begin(), entries->end(),
                              [&](const Json& value) {
                                  const auto* identity =
                                      std::get_if<std::string>(&value.value);
                                  return identity != nullptr &&
                                         *identity == asset_id;
                              }
                          );
    if (included) {
        if (entries != nullptr && matching != entries->end()) {
            result.json = std::string(source_json);
            return result;
        }
        if (entries == nullptr && unit->find(field) == unit->end()) {
            auto inserted = unit->emplace(field, Json{Array{}});
            entries = std::get_if<Array>(&inserted.first->second.value);
        }
        if (entries == nullptr || entries->size() >= 65535) {
            refuse_edit(
                result, SourceDiagnosticCode::invalid_value,
                "$.unitTypes[" + std::to_string(unit_index) + "]." + field,
                "role loadout list is not writable or is full"
            );
            return result;
        }
        entries->push_back(Json{std::string(asset_id)});
    } else {
        if (entries == nullptr || matching == entries->end()) {
            result.json = std::string(source_json);
            return result;
        }
        entries->erase(matching);
        if (entries->empty()) unit->erase(field);
    }

    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    const CompileResult compiled = after ? compile(after.source) : CompileResult{};
    if (after && compiled) return result;
    result.json.clear();
    refuse_edit(
        result, SourceDiagnosticCode::invalid_value,
        "$.unitTypes[" + std::to_string(unit_index) + "]." + field,
        "role loadout edit would make this playable project invalid"
    );
    return result;
}


SourceTextResult set_source_unit_type_drops_json(
    std::string_view source_json,
    std::string_view unit_type_id,
    std::string_view drops_json
) {
    SourceTextResult result;
    const SourceParseResult before = parse_source_project_json(source_json);
    if (!before) { result.diagnostics = before.diagnostics; return result; }
    Json document;
    Json requested;
    try {
        document = JsonParser(source_json).parse();
        requested = JsonParser(drops_json).parse();
    } catch (const JsonError&) {
        refuse_edit(result, SourceDiagnosticCode::invalid_json, "$.unitTypes", "drops must be JSON");
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    auto* units = root == nullptr ? nullptr : mutable_array(*root, "unitTypes");
    std::size_t index = 0;
    auto* unit = units == nullptr ? nullptr : find_object_by_id(*units, unit_type_id, &index);
    const std::string path = "$.unitTypes[" + std::to_string(index) + "]";
    if (!valid_source_key(unit_type_id) || unit == nullptr) {
        refuse_edit(result, SourceDiagnosticCode::invalid_value, "$.unitTypes", "role was not found");
        return result;
    }
    const auto* fields = std::get_if<Object>(&requested.value);
    if (fields == nullptr) {
        refuse_edit(result, SourceDiagnosticCode::invalid_value, path, "drops must be an object");
        return result;
    }
    for (const auto& entry : *fields) {
        if (entry.first != "dropGold" && entry.first != "dropWeaponId" && entry.first != "dropWeaponChance" &&
            entry.first != "dropItemId" && entry.first != "dropChance") {
            refuse_edit(result, SourceDiagnosticCode::invalid_value, path, "unknown drop field");
            return result;
        }
    }
    for (const auto& pair : {std::pair{"dropItemId", "dropChance"}, std::pair{"dropWeaponId", "dropWeaponChance"}}) {
        const auto identity = fields->find(pair.first);
        if ((identity == fields->end()) != (fields->find(pair.second) == fields->end())) {
            refuse_edit(result, SourceDiagnosticCode::invalid_value, path, "drop identity and chance must be authored together");
            return result;
        }
        if (identity == fields->end()) continue;
        const auto* key = std::get_if<std::string>(&identity->second.value);
        const char* collection = std::string_view(pair.first) == "dropItemId" ? "items" : "weapons";
        auto* assets = mutable_array(*root, collection);
        if (key == nullptr || !valid_source_key(*key) || assets == nullptr || find_object_by_id(*assets, *key) == nullptr) {
            refuse_edit(result, SourceDiagnosticCode::invalid_value, path + "." + pair.first, "drop was not found in the project");
            return result;
        }
    }
    for (const char* key : {"dropGold", "dropWeaponId", "dropWeaponChance", "dropItemId", "dropChance"}) {
        const auto value = fields->find(key);
        if (value == fields->end()) unit->erase(key);
        else (*unit)[key] = value->second;
    }
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const SourceParseResult after = parse_source_project_json(result.json);
    if (after && compile(after.source)) return result;
    result.json.clear();
    refuse_edit(result, SourceDiagnosticCode::invalid_value, path, "drop edit would make this playable project invalid");
    return result;
}

namespace {
SourceTextResult set_source_inventory_field(
    std::string_view source_json, std::string_view collection,
    std::string_view identity, std::string_view field, const Json* value
) {
    SourceTextResult result;
    const auto before = parse_source_project_json(source_json);
    if (!before) { result.diagnostics = before.diagnostics; return result; }
    Json document;
    try { document = JsonParser(source_json).parse(); }
    catch (const JsonError&) { return result; }
    auto* root = std::get_if<Object>(&document.value);
    auto* records = root == nullptr ? nullptr : mutable_array(*root, collection);
    auto* record = records == nullptr ? nullptr : find_object_by_id(*records, identity);
    const std::string path = "$." + std::string(collection);
    if (!valid_source_key(identity) || record == nullptr) {
        refuse_edit(result, SourceDiagnosticCode::invalid_value, path, "inventory owner was not found");
        return result;
    }
    if (value == nullptr) record->erase(std::string(field));
    else (*record)[std::string(field)] = *value;
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const auto after = parse_source_project_json(result.json);
    if (after && compile(after.source)) return result;
    result.json.clear();
    refuse_edit(result, SourceDiagnosticCode::invalid_value, path,
        "inventory edit would make this playable project invalid");
    return result;
}
}  // namespace

SourceTextResult set_source_unit_type_carry_capacity_json(
    std::string_view source_json, std::string_view unit_type_id,
    std::int64_t capacity, bool stated
) {
    if (stated && (capacity < 0 || capacity > 64)) {
        SourceTextResult result;
        refuse_edit(result, SourceDiagnosticCode::invalid_value, "$.unitTypes", "carryCapacity must be between 0 and 64");
        return result;
    }
    const Json value{capacity};
    return set_source_inventory_field(source_json, "unitTypes", unit_type_id, "carryCapacity", stated ? &value : nullptr);
}

SourceTextResult set_source_campaign_inventory_mode_json(
    std::string_view source_json, std::string_view campaign_id, std::string_view mode
) {
    if (!mode.empty() && mode != "carried") {
        SourceTextResult result;
        refuse_edit(result, SourceDiagnosticCode::invalid_value, "$.campaigns", "inventory mode must be carried, or empty to omit it");
        return result;
    }
    const Json value{std::string(mode)};
    return set_source_inventory_field(source_json, "campaigns", campaign_id, "inventoryMode", mode.empty() ? nullptr : &value);
}

SourceTextResult set_source_campaign_node_shop_json(
    std::string_view source_json, std::string_view campaign_id,
    std::string_view node_id, std::string_view shop_json
) {
    SourceTextResult result;
    const auto before = parse_source_project_json(source_json);
    if (!before) { result.diagnostics = before.diagnostics; return result; }
    Json document;
    Json shop;
    try {
        document = JsonParser(source_json).parse();
        shop = JsonParser(shop_json).parse();
    } catch (const JsonError& error) {
        refuse_edit(result, SourceDiagnosticCode::invalid_json, "$.campaigns.flow.nodes.shop",
                    "shop is not readable JSON: " + std::string(error.what()));
        return result;
    }
    auto* root = std::get_if<Object>(&document.value);
    auto* campaigns = root == nullptr ? nullptr : mutable_array(*root, "campaigns");
    auto* campaign = campaigns == nullptr ? nullptr : find_object_by_id(*campaigns, campaign_id);
    auto* flow = campaign == nullptr ? nullptr : mutable_object(*campaign, "flow");
    auto* nodes = flow == nullptr ? nullptr : mutable_array(*flow, "nodes");
    auto* node = nodes == nullptr ? nullptr : find_object_by_id(*nodes, node_id);
    if (!valid_source_key(campaign_id) || !valid_source_key(node_id) || node == nullptr) {
        refuse_edit(result, SourceDiagnosticCode::invalid_value, "$.campaigns.flow.nodes",
                    "shop battle was not found");
        return result;
    }
    if (std::holds_alternative<std::nullptr_t>(shop.value)) node->erase("shop");
    else (*node)["shop"] = std::move(shop);
    const bool was_playable = static_cast<bool>(compile(before.source));
    finish_document_edit(document, result);
    if (!result || !was_playable) return result;
    const auto after = parse_source_project_json(result.json);
    if (after && compile(after.source)) return result;
    result.json.clear();
    refuse_edit(result, SourceDiagnosticCode::invalid_value, "$.campaigns.flow.nodes.shop",
                "shop edit would make this playable project invalid");
    return result;
}

}  // namespace grandleon::game_content
