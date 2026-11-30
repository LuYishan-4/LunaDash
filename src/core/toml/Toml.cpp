#include "core/toml/Toml.hpp"

#define TOML_HEADER_ONLY 1
#define TOML_EXCEPTIONS 0
#include <toml++/toml.hpp>

#include <algorithm>
#include <cstddef>
#include <sstream>
#include <utility>
#include <vector>

namespace LunaDash {
namespace {

using Json = nlohmann::json;

void setError(std::string *error, std::string message) {
  if (error)
    *error = std::move(message);
}

Json toJson(const toml::node &node) {
  if (const auto *table = node.as_table()) {
    Json result = Json::object();
    for (const auto &[key, value] : *table)
      result[std::string(key.str())] = toJson(value);
    return result;
  }
  if (const auto *array = node.as_array()) {
    Json result = Json::array();
    for (const auto &value : *array)
      result.push_back(toJson(value));
    return result;
  }
  if (const auto value = node.value_exact<std::string>())
    return *value;
  if (const auto value = node.value_exact<bool>())
    return *value;
  if (const auto value = node.value_exact<std::int64_t>())
    return *value;
  if (const auto value = node.value_exact<double>())
    return *value;
  std::ostringstream text;
  node.visit([&text](const auto &value) { text << value; });
  return text.str();
}

// Without nulls and empty objects, which need no place in the file.
Json pruned(const Json &value) {
  if (!value.is_object())
    return value;
  Json result = Json::object();
  for (const auto &[key, member] : value.items()) {
    auto kept = pruned(member);
    if (!kept.is_null() && !(kept.is_object() && kept.empty()))
      result[key] = std::move(kept);
  }
  return result;
}

std::string quoted(const std::string &text) {
  auto result = Json(text).dump();
  for (std::size_t at = 0; (at = result.find('\x7f', at)) != std::string::npos;)
    result.replace(at, 1, "\\u007F");
  return result;
}

std::string keyText(const std::string &key) {
  const bool bare =
      !key.empty() && std::ranges::all_of(key, [](unsigned char character) {
        return (character >= 'a' && character <= 'z') ||
               (character >= 'A' && character <= 'Z') ||
               (character >= '0' && character <= '9') || character == '_' ||
               character == '-';
      });
  return bare ? key : quoted(key);
}

std::string valueText(const Json &value) {
  if (value.is_string())
    return quoted(value.get<std::string>());
  if (value.is_array()) {
    std::string result = "[";
    for (const auto &entry : value)
      result += (result.size() > 1 ? ", " : "") + valueText(entry);
    return result + "]";
  }
  if (value.is_object()) {
    std::string result = "{";
    for (const auto &[key, member] : value.items())
      result += (result.size() > 1 ? ", " : " ") + keyText(key) + " = " +
                valueText(member);
    return result.size() > 1 ? result + " }" : "{}";
  }
  return value.dump();
}

std::string entryText(const std::string &key, const Json &value) {
  return keyText(key) + " = " + valueText(value) + "\n";
}

std::string pathText(const std::string &parent, const std::string &key) {
  return parent.empty() ? keyText(key) : parent + "." + keyText(key);
}

// A table and those in it, each under its own header.
void renderTable(const std::string &path, const Json &table, std::string *text) {
  std::string entries;
  for (const auto &[key, value] : table.items())
    if (!value.is_object())
      entries += entryText(key, value);
  if (!path.empty() && !entries.empty())
    *text += (text->empty() ? "[" : "\n[") + path + "]\n";
  *text += entries;
  for (const auto &[key, value] : table.items())
    if (value.is_object())
      renderTable(pathText(path, key), value, text);
}

// Collects the edits that turn a parsed document into what is wanted. Byte
// ranges of the text, so they apply from the last one back.
class Editor final {
public:
  Editor(std::string_view text, const toml::table &document) : text_(text) {
    lines_.push_back(0);
    for (std::size_t at = 0; at < text_.size(); ++at)
      if (text_[at] == '\n')
        lines_.push_back(at + 1);
    collectHeaders(document);
    std::ranges::sort(headers_);
    const auto repeated = std::ranges::unique(headers_);
    headers_.erase(repeated.begin(), repeated.end());
  }

  std::string apply(const toml::table &document, const Json &wanted) {
    update(document, wanted, {}, true);
    // What is added where something is removed goes in after the removal.
    std::ranges::stable_sort(edits_, {}, [](const Edit &edit) {
      return std::pair(edit.begin, edit.end);
    });
    std::string result(text_);
    for (auto edit = edits_.rbegin(); edit != edits_.rend(); ++edit)
      result.replace(edit->begin, edit->end - edit->begin, edit->text);
    if (!appended_.empty()) {
      if (!result.empty() && result.back() != '\n')
        result += '\n';
      if (!result.empty())
        result += '\n';
      result += appended_;
    }
    return result;
  }

private:
  struct Edit {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::string text;
  };

  // toml++ counts columns in characters, not bytes.
  std::size_t offset(const toml::source_position &position) const {
    if (position.line < 1 || position.line > lines_.size())
      return text_.size();
    std::size_t at = lines_[position.line - 1];
    for (auto column = position.column; column > 1 && at < text_.size(); --column) {
      ++at;
      while (at < text_.size() &&
             (static_cast<unsigned char>(text_[at]) & 0xc0) == 0x80)
        ++at;
    }
    return at;
  }

  std::size_t lineStart(std::size_t at) const {
    const auto newline = at == 0 ? std::string_view::npos : text_.rfind('\n', at - 1);
    return newline == std::string_view::npos ? 0 : newline + 1;
  }

  std::size_t nextLine(std::size_t at) const {
    const auto newline = text_.find('\n', at);
    return newline == std::string_view::npos ? text_.size() : newline + 1;
  }

  // Where the [header] that made the table starts; not for dotted keys.
  std::optional<std::size_t> madeBy(const toml::table &table) const {
    const auto at = offset(table.source().begin);
    if (table.is_inline() || at >= text_.size() || text_[at] != '[' ||
        text_.substr(lineStart(at), at - lineStart(at)).find_first_not_of(" \t") !=
            std::string_view::npos)
      return std::nullopt;
    return lineStart(at);
  }

  // Where the table's own [header] starts: a table that only exists for the
  // ones in it, as `a` in [a.b], was made by theirs.
  std::optional<std::size_t> headerOf(const toml::table &table) const {
    const auto header = madeBy(table);
    if (!header)
      return std::nullopt;
    for (const auto &[key, node] : table) {
      const auto *child = node.as_table();
      if (const auto *array = node.as_array(); array && !array->empty())
        child = array->front().as_table();
      if (child && madeBy(*child) == header)
        return std::nullopt;
    }
    return header;
  }

  // [[header]] tables, not an array written as a value.
  bool hasHeaders(const toml::node &node) const {
    const auto *array = node.as_array();
    return array && !array->empty() && array->front().is_table() &&
           madeBy(*array->front().as_table());
  }

  void collectHeaders(const toml::table &table) {
    for (const auto &[key, node] : table) {
      if (const auto *child = node.as_table()) {
        if (const auto header = madeBy(*child))
          headers_.push_back(*header);
        collectHeaders(*child);
      } else if (const auto *array = node.as_array()) {
        for (const auto &entry : *array)
          if (const auto *child = entry.as_table()) {
            if (const auto header = madeBy(*child))
              headers_.push_back(*header);
            collectHeaders(*child);
          }
      }
    }
  }

  void removeTable(const toml::table &table) {
    if (const auto header = headerOf(table)) {
      const auto next = std::ranges::upper_bound(headers_, *header);
      std::size_t end = next == headers_.end() ? text_.size() : *next;
      // Comments above the next header belong to it.
      while (next != headers_.end() && end > *header) {
        const auto line = lineStart(end - 1);
        const auto first = text_.find_first_not_of(" \t\r", line);
        if (line <= *header || first == std::string_view::npos ||
            text_[first] != '#')
          break;
        end = line;
      }
      edits_.push_back({*header, end, {}});
    }
    for (const auto &[key, node] : table)
      removeTables(node);
  }

  // The tables under headers of their own, in or below `node`.
  void removeTables(const toml::node &node) {
    if (const auto *table = node.as_table(); table && !table->is_inline())
      removeTable(*table);
    else if (hasHeaders(node))
      for (const auto &entry : *node.as_array())
        removeTable(*entry.as_table());
  }

  void update(const toml::table &table, const Json &wanted,
              const std::string &path, bool root) {
    std::size_t last = 0;
    bool entries = false;
    std::string added;
    const auto add = [&](const std::string &name, const Json &value) {
      if (value.is_object())
        renderTable(pathText(path, name), value, &appended_);
      else
        added += entryText(name, value);
    };
    for (const auto &[key, node] : table) {
      const std::string name(key.str());
      const auto want = wanted.find(name);
      const bool kept = want != wanted.end();
      const auto *child = node.as_table();
      const bool block = child && !child->is_inline();
      if (block && kept && want->is_object()) {
        update(*child, *want, pathText(path, name), false);
      } else if (block || hasHeaders(node)) {
        if (kept && pruned(toJson(node)) == *want)
          continue;
        removeTables(node);
        if (kept)
          add(name, *want);
      } else {
        const auto begin = offset(node.source().begin);
        const auto end = offset(node.source().end);
        entries = true;
        last = std::max(last, nextLine(end));
        if (!kept)
          edits_.push_back(
              {lineStart(offset(key.source().begin)), nextLine(end), {}});
        else if (pruned(toJson(node)) != *want)
          edits_.push_back({begin, end, valueText(*want)});
      }
    }
    for (const auto &[name, value] : wanted.items())
      if (!table.contains(name))
        add(name, value);
    if (added.empty())
      return;
    const auto header = root ? std::nullopt : headerOf(table);
    if (!root && !entries && !header) {
      appended_ += (appended_.empty() ? "[" : "\n[") + path + "]\n" + added;
      return;
    }
    const std::size_t at = entries ? last : root ? 0 : nextLine(*header);
    if (at > 0 && text_[at - 1] != '\n')
      added.insert(0, "\n");
    if (root && !entries && !text_.empty())
      added += "\n";
    edits_.push_back({at, at, std::move(added)});
  }

  std::string_view text_;
  std::vector<std::size_t> lines_;
  std::vector<std::size_t> headers_;
  std::vector<Edit> edits_;
  std::string appended_;
};

std::string describe(const toml::parse_error &error) {
  const auto at = error.source().begin;
  return "line " + std::to_string(at.line) + ", column " +
         std::to_string(at.column) + ": " + std::string(error.description());
}

} // namespace

std::optional<Json> parseToml(std::string_view text, std::string *error) {
  const auto result = toml::parse(text);
  if (!result) {
    setError(error, describe(result.error()));
    return std::nullopt;
  }
  return toJson(result.table());
}

std::optional<std::string> updateToml(std::string_view text, const Json &contents,
                                      std::string *error) {
  const auto document = toml::parse(text);
  if (!document) {
    setError(error, describe(document.error()));
    return std::nullopt;
  }
  if (!contents.is_object()) {
    setError(error, "Expected a table of settings.");
    return std::nullopt;
  }
  try {
    const auto wanted = pruned(contents);
    const auto holds = [&wanted](const std::string &candidate) {
      const auto parsed = parseToml(candidate);
      return parsed && pruned(*parsed) == wanted;
    };
    if (pruned(toJson(document.table())) == wanted)
      return std::string(text);
    auto edited = Editor(text, document.table()).apply(document.table(), wanted);
    if (holds(edited))
      return edited;
    std::string rendered;
    renderTable({}, wanted, &rendered);
    if (holds(rendered))
      return rendered;
  } catch (const Json::exception &) {
    // Not valid UTF-8.
  }
  setError(error, "These settings cannot be written as TOML.");
  return std::nullopt;
}

} // namespace LunaDash
