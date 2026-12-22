// IDS-Bolt — deterministic JSON / HTML report rendering (shared by CLI and WASM API).
#pragma once

#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_set>
#include "eval.hpp"

namespace ifcbolt {

// Replaces invalid UTF-8 sequences with U+FFFD so JSON/HTML output is always well-formed,
// even when dirty IDS input carried raw non-UTF-8 bytes.
inline std::string sanitizeUtf8(const std::string& s) {
  std::string o;
  o.reserve(s.size());
  size_t i = 0, n = s.size();
  while (i < n) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) { o.push_back(static_cast<char>(c)); ++i; continue; }
    size_t len = 0;
    if (c >= 0xC2 && c <= 0xDF) len = 2;
    else if (c >= 0xE0 && c <= 0xEF) len = 3;
    else if (c >= 0xF0 && c <= 0xF4) len = 4;
    bool ok = len != 0 && i + len <= n;
    if (ok) {
      const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data()) + i;
      for (size_t k = 1; k < len; ++k) if ((p[k] & 0xC0) != 0x80) { ok = false; break; }
      if (ok) {
        if (c == 0xE0 && p[1] < 0xA0) ok = false;
        else if (c == 0xED && p[1] >= 0xA0) ok = false;
        else if (c == 0xF0 && p[1] < 0x90) ok = false;
        else if (c == 0xF4 && p[1] >= 0x90) ok = false;
      }
    }
    if (ok) { o.append(s, i, len); i += len; }
    else { o += "\xEF\xBF\xBD"; ++i; }
  }
  return o;
}
inline std::string fixed2(double v) {
  std::ostringstream os;
  os << std::fixed << std::setprecision(1) << v;
  return os.str();
}
inline std::string jsonEsc(const std::string& raw) {
  const std::string s = sanitizeUtf8(raw);
  std::string o;
  o.reserve(s.size() + 8);
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o.push_back((char)c);
    }
  }
  return o;
}
inline std::string htmlEsc(const std::string& raw) {
  const std::string s = sanitizeUtf8(raw);
  std::string o;
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      default: o.push_back(c);
    }
  }
  return o;
}
inline std::string makeJson(const std::string& modelPath, const std::string& idsPath, const Model& model,
                            const IdsDocument& doc, const Evaluator::Result& res, double ms) {
  (void)doc; (void)ms;
  std::ostringstream o;
  o << "{\n";
  o << "  \"tool\": \"ids-bolt\",\n  \"version\": \"1.1.0\",\n";
  o << "  \"model\": \"" << jsonEsc(modelPath) << "\",\n";
  o << "  \"specification\": \"" << jsonEsc(idsPath) << "\",\n";
  o << "  \"schema\": \"" << jsonEsc(model.schemaId) << "\",\n";
  o << "  \"entities\": " << model.countEntities() << ",\n";
  o << "  \"ignored_entities\": " << model.ignoredEntities << ",\n";
  o << "  \"passed\": " << (res.passed ? "true" : "false") << ",\n";
  o << "  \"failure_limit\": " << res.failureLimit << ",\n";
  o << "  \"total_failures\": " << res.totalFailures << ",\n";
  o << "  \"returned_failures\": " << res.returnedFailures << ",\n";
  o << "  \"summary\": {\"specifications\": " << res.specs.size() << ", \"passed\": " << (res.specs.size() - res.failedCount)
    << ", \"failed\": " << res.failedCount << "},\n";
  o << "  \"specifications\": [\n";
  for (size_t i = 0; i < res.specs.size(); ++i) {
    const auto& s = res.specs[i];
    o << "    {\"name\": \"" << jsonEsc(s.name) << "\", \"identifier\": \"" << jsonEsc(s.identifier)
      << "\", \"passed\": " << (s.passed ? "true" : "false") << ", \"invalid\": " << (s.invalid ? "true" : "false")
      << ", \"applicable\": " << s.applicable << ", \"failed\": " << s.failed
      << ", \"total_failures\": " << s.totalFailures << ", \"failures\": [";
    for (size_t j = 0; j < s.failures.size(); ++j) {
      const auto& f = s.failures[j];
      if (j) o << ", ";
      o << "{\"step_id\": " << f.stepId << ", \"guid\": \"" << jsonEsc(f.guid) << "\", \"ifc_type\": \""
        << jsonEsc(f.ifcType) << "\", \"facet\": \"" << jsonEsc(f.facet) << "\", \"message\": \""
        << jsonEsc(f.message) << "\"}";
    }
    o << "]}" << (i + 1 < res.specs.size() ? "," : "") << "\n";
  }
  o << "  ]\n";
  o << "}\n";
  return o.str();
}

inline std::string makeHtml(const std::string& modelPath, const std::string& idsPath, const Model& model,
                            const IdsDocument& doc, const Evaluator::Result& res, double ms) {
  (void)doc;
  std::ostringstream o;
  o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
       "<title>IDS-Bolt report</title><style>"
       "body{font:15px/1.5 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;margin:0;background:#0f172a;color:#e2e8f0}"
       ".wrap{max-width:1180px;margin:0 auto;padding:28px 20px}header{border-bottom:1px solid #334155;padding-bottom:16px;margin-bottom:20px}"
       "h1{margin:0 0 6px;font-size:24px}h2{font-size:16px;margin:22px 0 8px}.muted{color:#94a3b8;font-size:13px}"
       ".badge{display:inline-block;padding:8px 16px;border-radius:999px;font-weight:700;margin:14px 0}"
       ".pass{background:#064e3b;color:#6ee7b7;border:1px solid #10b981}.fail{background:#7f1d1d;color:#fecaca;border:1px solid #ef4444}"
       ".card{background:#1e293b;border:1px solid #334155;border-radius:10px;padding:14px 16px;margin:10px 0}"
       ".card h2{font-size:15px;margin:0 0 6px}.ok{color:#34d399}.bad{color:#f87171}.tag{font-size:12px;color:#94a3b8}"
       "table{width:100%;border-collapse:collapse;font-size:13px;margin-top:8px}th,td{text-align:left;padding:7px 8px;border-bottom:1px solid #334155;vertical-align:top}"
       "th{color:#94a3b8;font-size:11px;text-transform:uppercase;letter-spacing:.04em}td.num,th.num{text-align:right}"
       "code{background:#0b1220;padding:1px 5px;border-radius:4px;font-size:12px;word-break:break-all}"
       "@media print{body{background:#fff;color:#111}.card{background:#fff;border-color:#ccc}.muted,.tag,th{color:#444}.bad{color:#b91c1c}.ok{color:#047857}code{background:#f3f4f6}"
       ".pass{background:#dcfce7;color:#166534}.fail{background:#fee2e2;color:#991b1b}th,td{border-color:#ddd}}"
       "</style></head><body><div class=\"wrap\">";
  o << "<header><h1>IDS-Bolt — IDS 1.0 validation report</h1>";
  o << "<div class=\"muted\">Model: <code>" << htmlEsc(modelPath) << "</code> &middot; schema <b>" << model.schemaId << "</b> &middot; "
    << model.countEntities() << " entities &middot; IDS: <code>" << htmlEsc(idsPath) << "</code></div>";
  o << "<span class=\"badge " << (res.passed ? "pass\">PASS" : "fail\">FAIL") << "</span>";
  o << "<div class=\"muted\">" << (res.specs.size() - res.failedCount) << " / " << res.specs.size()
    << " specifications passed &middot; " << fixed2(ms) << " ms &middot; 100% local, no upload</div></header>";
  o << "<div class=\"card\"><h2>Executive summary</h2><div class=\"tag\">"
    << res.totalFailures << " total failure(s) recorded; " << res.returnedFailures << " returned (limit: "
    << (res.failureLimit == 0 ? std::string("unlimited") : std::to_string(res.failureLimit))
    << "). A failure is one failed requirement on one IFC entity (or one specification-level error).</div></div>";
  for (size_t i = 0; i < res.specs.size(); ++i) {
    const auto& s = res.specs[i];
    o << "<div class=\"card\"><h2>" << (i + 1) << ". " << htmlEsc(s.name.empty() ? "(unnamed specification)" : s.name)
      << " <span class=\"" << (s.passed ? "ok\">PASS" : "bad\">FAIL") << "</span></h2>";
    o << "<div class=\"tag\">applicable: " << s.applicable << " &middot; failed entities: " << s.failed
      << " &middot; failures recorded: " << s.totalFailures;
    if (!s.identifier.empty()) o << " &middot; id: " << htmlEsc(s.identifier);
    if (s.invalid) o << " &middot; <b>invalid IDS</b>";
    o << "</div>";
    if (!s.failures.empty()) {
      o << "<table><thead><tr><th>GlobalId</th><th class=\"num\">#STEP ID</th><th>IFC type</th><th>Facet</th><th>Reason</th></tr></thead><tbody>";
      for (const auto& f : s.failures) {
        o << "<tr><td><code>" << htmlEsc(f.guid.empty() ? "—" : f.guid) << "</code></td>";
        o << "<td class=\"num\">" << (f.stepId ? "#" + std::to_string(f.stepId) : std::string("—")) << "</td>";
        o << "<td>" << htmlEsc(f.ifcType.empty() ? "—" : f.ifcType) << "</td>";
        o << "<td>" << htmlEsc(f.facet.empty() ? "—" : f.facet) << "</td>";
        o << "<td>" << htmlEsc(f.message) << "</td></tr>";
      }
      o << "</tbody></table>";
    }
    o << "</div>";
  }
  o << "<div class=\"muted\">Generated by IDS-Bolt 1.1.0 &middot; deterministic JSON, single-threaded, offline</div></div></body></html>\n";
  return o.str();
}

inline std::string makeSarif(const std::string& modelPath, const std::string& idsPath, const Model& model,
                             const IdsDocument& doc, const Evaluator::Result& res) {
  (void)doc;
  std::string uri = modelPath;
  for (char& c : uri) if (c == '\\') c = '/';
  std::unordered_set<std::string> seenRules;
  std::vector<std::string> ruleIds;
  ruleIds.reserve(res.specs.size());
  for (size_t i = 0; i < res.specs.size(); ++i) {
    const auto& s = res.specs[i];
    std::string id = s.identifier.empty() ? "idsbolt-spec-" + std::to_string(i + 1) : s.identifier;
    std::string base = id;
    int suffix = 2;
    while (!seenRules.insert(id).second) id = base + "-" + std::to_string(suffix++);
    ruleIds.push_back(id);
  }
  std::ostringstream o;
  o << "{\n";
  o << "  \"$schema\": \"https://json.schemastore.org/sarif-2.1.0.json\",\n";
  o << "  \"version\": \"2.1.0\",\n";
  o << "  \"runs\": [\n    {\n";
  o << "      \"tool\": {\n        \"driver\": {\n";
  o << "          \"name\": \"IDS-Bolt\",\n          \"version\": \"1.1.0\",\n";
  o << "          \"rules\": [\n";
  for (size_t i = 0; i < res.specs.size(); ++i) {
    const auto& s = res.specs[i];
    o << "            {\"id\": \"" << jsonEsc(ruleIds[i]) << "\", \"name\": \"IdsSpecification" << (i + 1)
      << "\", \"shortDescription\": {\"text\": \"" << jsonEsc(s.name.empty() ? "(unnamed specification)" : s.name)
      << "\"}";
    if (!s.identifier.empty()) o << ", \"properties\": {\"specification_identifier\": \"" << jsonEsc(s.identifier) << "\"}";
    o << "}" << (i + 1 < res.specs.size() ? "," : "") << "\n";
  }
  o << "          ]\n        }\n      },\n";
  o << "      \"columnKind\": \"utf16CodeUnits\",\n";
  o << "      \"properties\": {\"model\": \"" << jsonEsc(modelPath) << "\", \"specification\": \"" << jsonEsc(idsPath)
    << "\", \"schema\": \"" << jsonEsc(model.schemaId) << "\", \"entities\": " << model.countEntities()
    << ", \"failure_limit\": " << res.failureLimit << ", \"total_failures\": " << res.totalFailures
    << ", \"returned_failures\": " << res.returnedFailures << "},\n";
  o << "      \"results\": [\n";
  bool firstResult = true;
  for (size_t i = 0; i < res.specs.size(); ++i) {
    const auto& s = res.specs[i];
    for (const auto& f : s.failures) {
      if (!firstResult) o << ",\n";
      firstResult = false;
      std::string text = f.message;
      if (!f.guid.empty()) text += " [GlobalId: " + f.guid + "]";
      o << "        {\"ruleId\": \"" << jsonEsc(ruleIds[i]) << "\", \"ruleIndex\": " << i << ", \"level\": \"error\", \"kind\": \"fail\", ";
      o << "\"message\": {\"text\": \"" << jsonEsc(text) << "\"}, ";
      o << "\"locations\": [{\"physicalLocation\": {\"artifactLocation\": {\"uri\": \"" << jsonEsc(uri)
        << "\"}, \"region\": {\"startLine\": 1}}, \"logicalLocations\": [{\"fullyQualifiedName\": \"#"
        << f.stepId << "\", \"kind\": \"" << jsonEsc(f.ifcType.empty() ? "specification" : f.ifcType) << "\"}]}], ";
      o << "\"properties\": {\"specification\": \"" << jsonEsc(s.name) << "\", \"specification_index\": " << (i + 1)
        << ", \"step_id\": " << f.stepId << ", \"guid\": \"" << jsonEsc(f.guid) << "\", \"ifc_type\": \""
        << jsonEsc(f.ifcType) << "\", \"facet\": \"" << jsonEsc(f.facet) << "\", \"message\": \"" << jsonEsc(f.message) << "\"}}";
    }
  }
  o << "\n      ]\n    }\n  ]\n}\n";
  return o.str();
}

}  // namespace ifcbolt
