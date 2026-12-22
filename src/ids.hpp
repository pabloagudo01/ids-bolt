// IDS-Bolt — IDS 1.0 XML parser and data model (self-contained XML DOM, no external libraries).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ifcbolt {

struct XmlNode {
  std::string tag;  // local name (prefix stripped)
  std::vector<std::pair<std::string, std::string>> attrs;  // local attribute names
  std::vector<std::unique_ptr<XmlNode>> children;
  std::string text;  // concatenated direct text

  const XmlNode* child(std::string_view t) const {
    for (const auto& c : children)
      if (c->tag == t) return c.get();
    return nullptr;
  }
  std::vector<const XmlNode*> childrenNamed(std::string_view t) const {
    std::vector<const XmlNode*> r;
    for (const auto& c : children)
      if (c->tag == t) r.push_back(c.get());
    return r;
  }
  std::string attr(std::string_view name, const std::string& def = "") const {
    for (const auto& a : attrs)
      if (a.first == name) return a.second;
    return def;
  }
  bool hasAttr(std::string_view name) const {
    for (const auto& a : attrs)
      if (a.first == name) return true;
    return false;
  }
  std::string trimmedText() const {
    size_t a = 0, b = text.size();
    while (a < b && static_cast<unsigned char>(text[a]) <= ' ') ++a;
    while (b > a && static_cast<unsigned char>(text[b - 1]) <= ' ') --b;
    return text.substr(a, b - a);
  }
};

class XmlParser {
 public:
  bool parse(const std::string& input, XmlNode& root, std::string& err) {
    s_ = input; n_ = input.size(); p_ = 0;
    // Skip UTF-8 BOM.
    if (n_ >= 3 && static_cast<unsigned char>(s_[0]) == 0xEF && static_cast<unsigned char>(s_[1]) == 0xBB &&
        static_cast<unsigned char>(s_[2]) == 0xBF)
      p_ = 3;
    skipMisc();
    if (p_ >= n_ || s_[p_] != '<') { err = "XML: no root element"; return false; }
    if (!parseElement(root, err)) return false;
    skipMisc();
    return true;
  }

 private:
  std::string s_;
  size_t n_ = 0, p_ = 0;
  int depth_ = 0;
  static constexpr int kMaxXmlDepth = 256;

  static bool isWs(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

  void skipWs() { while (p_ < n_ && isWs(s_[p_])) ++p_; }

  void skipMisc() {
    while (true) {
      skipWs();
      if (p_ + 3 < n_ && s_.compare(p_, 4, "<!--") == 0) {
        size_t e = s_.find("-->", p_ + 4);
        p_ = (e == std::string::npos) ? n_ : e + 3;
      } else if (p_ + 1 < n_ && s_.compare(p_, 2, "<?") == 0) {
        size_t e = s_.find("?>", p_ + 2);
        p_ = (e == std::string::npos) ? n_ : e + 2;
      } else if (p_ + 1 < n_ && s_.compare(p_, 2, "<!") == 0) {
        // DOCTYPE or other declaration; handle optional internal subset [...]
        size_t q = p_ + 2;
        int bracket = 0;
        while (q < n_) {
          if (s_[q] == '[') ++bracket;
          else if (s_[q] == ']') --bracket;
          else if (s_[q] == '>' && bracket <= 0) break;
          ++q;
        }
        p_ = (q < n_) ? q + 1 : n_;
      } else break;
    }
  }

  static std::string localName(const std::string& raw) {
    size_t c = raw.find(':');
    return c == std::string::npos ? raw : raw.substr(c + 1);
  }

  static void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out.push_back(static_cast<char>(cp));
    else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }

  static std::string decodeEntities(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
      if (in[i] != '&') { out.push_back(in[i]); continue; }
      size_t semi = in.find(';', i + 1);
      if (semi == std::string_view::npos || semi - i > 12) { out.push_back('&'); continue; }
      std::string_view ent = in.substr(i + 1, semi - i - 1);
      if (ent == "amp") out.push_back('&');
      else if (ent == "lt") out.push_back('<');
      else if (ent == "gt") out.push_back('>');
      else if (ent == "quot") out.push_back('"');
      else if (ent == "apos") out.push_back('\'');
      else if (!ent.empty() && ent[0] == '#') {
        uint32_t cp = 0;
        if (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')) cp = static_cast<uint32_t>(std::strtoul(std::string(ent.substr(2)).c_str(), nullptr, 16));
        else cp = static_cast<uint32_t>(std::strtoul(std::string(ent.substr(1)).c_str(), nullptr, 10));
        appendUtf8(out, cp);
      } else {
        out.append(in.substr(i, semi - i + 1));
      }
      i = semi;
    }
    return out;
  }

  bool parseName(std::string& out, std::string& err) {
    size_t st = p_;
    while (p_ < n_) {
      char c = s_[p_];
      if (isWs(c) || c == '>' || c == '/' || c == '=' || c == '<') break;
      ++p_;
    }
    if (p_ == st) { err = "XML: expected name"; return false; }
    out = s_.substr(st, p_ - st);
    return true;
  }

  bool parseElement(XmlNode& node, std::string& err) {
    // Assumes s_[p_] == '<'
    if (depth_ >= kMaxXmlDepth) { err = "XML: element nesting exceeds limit"; return false; }
    struct DepthGuard { int& d; explicit DepthGuard(int& x) : d(x) { ++d; } ~DepthGuard() { --d; } } depthGuard(depth_);
    ++p_;
    std::string rawTag;
    if (!parseName(rawTag, err)) return false;
    node.tag = localName(rawTag);
    // Attributes
    while (true) {
      skipWs();
      if (p_ >= n_) { err = "XML: unterminated start tag"; return false; }
      if (s_[p_] == '/') {
        if (p_ + 1 < n_ && s_[p_ + 1] == '>') { p_ += 2; return true; }
        err = "XML: malformed self-closing tag"; return false;
      }
      if (s_[p_] == '>') { ++p_; break; }
      std::string aname;
      if (!parseName(aname, err)) return false;
      skipWs();
      if (p_ >= n_ || s_[p_] != '=') { err = "XML: expected '=' after attribute " + aname; return false; }
      ++p_;
      skipWs();
      if (p_ >= n_ || (s_[p_] != '"' && s_[p_] != '\'')) { err = "XML: expected quoted attribute value"; return false; }
      char q = s_[p_++];
      size_t vs = p_;
      while (p_ < n_ && s_[p_] != q) ++p_;
      if (p_ >= n_) { err = "XML: unterminated attribute value"; return false; }
      std::string aval = decodeEntities(std::string_view(s_).substr(vs, p_ - vs));
      ++p_;
      node.attrs.emplace_back(localName(aname), std::move(aval));
    }
    // Content
    while (p_ < n_) {
      if (s_[p_] == '<') {
        if (p_ + 1 < n_ && s_[p_ + 1] == '/') {
          p_ += 2;
          std::string closeTag;
          if (!parseName(closeTag, err)) return false;
          skipWs();
          if (p_ >= n_ || s_[p_] != '>') { err = "XML: malformed closing tag"; return false; }
          ++p_;
          if (closeTag != rawTag) { err = "XML: mismatched closing tag </" + closeTag + "> for <" + rawTag + ">"; return false; }
          return true;
        }
        if (p_ + 3 < n_ && s_.compare(p_, 4, "<!--") == 0) {
          size_t e = s_.find("-->", p_ + 4);
          p_ = (e == std::string::npos) ? n_ : e + 3;
          continue;
        }
        if (p_ + 8 < n_ && s_.compare(p_, 9, "<![CDATA[") == 0) {
          size_t e = s_.find("]]>", p_ + 9);
          if (e == std::string::npos) { err = "XML: unterminated CDATA"; return false; }
          node.text.append(s_, p_ + 9, e - (p_ + 9));
          p_ = e + 3;
          continue;
        }
        if (p_ + 1 < n_ && s_[p_ + 1] == '?') {
          size_t e = s_.find("?>", p_ + 2);
          p_ = (e == std::string::npos) ? n_ : e + 2;
          continue;
        }
        auto child = std::make_unique<XmlNode>();
        if (!parseElement(*child, err)) return false;
        node.children.push_back(std::move(child));
      } else {
        size_t ts = p_;
        while (p_ < n_ && s_[p_] != '<') ++p_;
        node.text.append(decodeEntities(std::string_view(s_).substr(ts, p_ - ts)));
      }
    }
    err = "XML: unexpected EOF in <" + rawTag + ">";
    return false;
  }
};

// ------------------------- IDS 1.0 model -------------------------

enum class Cardinality { Required, Optional, Prohibited };
enum class FacetType { Entity, Attribute, Classification, Property, Material, PartOf };

struct Restriction {
  std::string base;  // e.g. "string", "integer", "double", "boolean", "decimal"
  std::vector<std::string> patterns;
  std::vector<std::string> enumerations;
  std::vector<double> minInclusive, maxInclusive, minExclusive, maxExclusive;
  bool hasLength = false;
  long length = 0;
  bool hasMinLength = false, hasMaxLength = false;
  long minLength = 0, maxLength = 0;
  bool empty() const {
    return patterns.empty() && enumerations.empty() && minInclusive.empty() && maxInclusive.empty() &&
           minExclusive.empty() && maxExclusive.empty() && !hasLength && !hasMinLength && !hasMaxLength;
  }
};

struct SimpleOrRestriction {
  bool present = false;
  bool isRestriction = false;
  std::string simple;
  Restriction restriction;
};

struct Facet {
  FacetType type = FacetType::Entity;
  Cardinality card = Cardinality::Required;
  SimpleOrRestriction name;          // entity class / attribute name
  SimpleOrRestriction predefined;    // entity predefinedType
  SimpleOrRestriction propertySet;   // property
  SimpleOrRestriction baseName;      // property
  SimpleOrRestriction value;         // attribute / property / classification / material
  SimpleOrRestriction system;        // classification
  std::string dataType;              // property
  std::string relation;              // partOf
};

struct Specification {
  std::string name, identifier, description, instructions;
  std::vector<std::string> ifcVersions;
  long minOccurs = 1;
  long maxOccurs = 1;  // -1 = unbounded
  std::vector<Facet> applicability;
  std::vector<Facet> requirements;
  bool hasApplicability = false;
};

struct IdsDocument {
  std::string title, version, description;
  std::vector<Specification> specifications;
};

class IdsParser {
 public:
  bool parseFile(const std::string& path, IdsDocument& doc, std::string& err) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) { err = "cannot open IDS file: " + path; return false; }
    std::string content;
    char buf[65536];
    size_t r;
    while ((r = std::fread(buf, 1, sizeof(buf), f)) > 0) content.append(buf, r);
    std::fclose(f);
    return parseString(content, doc, err);
  }

  bool parseString(const std::string& content, IdsDocument& doc, std::string& err) {
    XmlNode root;
    XmlParser xp;
    if (!xp.parse(content, root, err)) return false;
    if (root.tag != "ids") { err = "root element is not <ids>"; return false; }
    if (const XmlNode* info = root.child("info")) {
      if (const XmlNode* t = info->child("title")) doc.title = t->trimmedText();
      if (const XmlNode* v = info->child("version")) doc.version = v->trimmedText();
      if (const XmlNode* d = info->child("description")) doc.description = d->trimmedText();
    }
    const XmlNode* specs = root.child("specifications");
    if (!specs) { err = "IDS has no <specifications>"; return false; }
    for (const XmlNode* sn : specs->childrenNamed("specification")) {
      Specification sp;
      sp.name = sn->attr("name");
      sp.identifier = sn->attr("identifier");
      sp.description = sn->attr("description");
      sp.instructions = sn->attr("instructions");
      std::string ver = sn->attr("ifcVersion");
      // split on whitespace / commas
      std::string cur;
      for (char c : ver) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',') {
          if (!cur.empty()) { sp.ifcVersions.push_back(cur); cur.clear(); }
        } else cur.push_back(c);
      }
      if (!cur.empty()) sp.ifcVersions.push_back(cur);
      if (const XmlNode* ap = sn->child("applicability")) {
        sp.hasApplicability = true;
        if (ap->hasAttr("minOccurs")) sp.minOccurs = std::strtol(ap->attr("minOccurs").c_str(), nullptr, 10);
        if (ap->hasAttr("maxOccurs")) {
          std::string mx = ap->attr("maxOccurs");
          sp.maxOccurs = (mx == "unbounded") ? -1 : std::strtol(mx.c_str(), nullptr, 10);
        }
        if (ap->hasAttr("minOccurs")) sp.minOccurs = std::strtol(ap->attr("minOccurs").c_str(), nullptr, 10);
        if (ap->hasAttr("maxOccurs")) {
          std::string mx = ap->attr("maxOccurs");
          sp.maxOccurs = (mx == "unbounded") ? -1 : std::strtol(mx.c_str(), nullptr, 10);
        }
        for (const auto& c : ap->children) {
          Facet f;
          if (!parseFacet(*c, f, err)) return false;
          sp.applicability.push_back(std::move(f));
        }
      }
      if (const XmlNode* rq = sn->child("requirements")) {
        for (const auto& c : rq->children) {
          Facet f;
          if (!parseFacet(*c, f, err)) return false;
          sp.requirements.push_back(std::move(f));
        }
      }
      doc.specifications.push_back(std::move(sp));
    }
    return true;
  }

 private:
  static Cardinality parseCard(const XmlNode& n) {
    std::string c = n.attr("cardinality", "required");
    if (c == "optional") return Cardinality::Optional;
    if (c == "prohibited") return Cardinality::Prohibited;
    return Cardinality::Required;
  }

  static std::string stripPrefix(const std::string& s) {
    size_t c = s.find(':');
    return c == std::string::npos ? s : s.substr(c + 1);
  }

  static bool parseRestriction(const XmlNode& rn, Restriction& r, std::string& err) {
    std::string base = stripPrefix(rn.attr("base", "xs:string"));
    r.base = base;
    for (const auto& c : rn.children) {
      const std::string& t = c->tag;
      if (t == "annotation") continue;
      std::string v = c->hasAttr("value") ? c->attr("value") : c->trimmedText();
      if (t == "pattern") r.patterns.push_back(v);
      else if (t == "enumeration") r.enumerations.push_back(v);
      else if (t == "minInclusive") r.minInclusive.push_back(std::strtod(v.c_str(), nullptr));
      else if (t == "maxInclusive") r.maxInclusive.push_back(std::strtod(v.c_str(), nullptr));
      else if (t == "minExclusive") r.minExclusive.push_back(std::strtod(v.c_str(), nullptr));
      else if (t == "maxExclusive") r.maxExclusive.push_back(std::strtod(v.c_str(), nullptr));
      else if (t == "length") { r.hasLength = true; r.length = std::strtol(v.c_str(), nullptr, 10); }
      else if (t == "minLength") { r.hasMinLength = true; r.minLength = std::strtol(v.c_str(), nullptr, 10); }
      else if (t == "maxLength") { r.hasMaxLength = true; r.maxLength = std::strtol(v.c_str(), nullptr, 10); }
      // totalDigits / fractionDigits / whiteSpace are accepted but not enforced.
    }
    (void)err;
    return true;
  }

  static bool parseValueNode(const XmlNode* n, SimpleOrRestriction& out, std::string& err) {
    if (!n) return true;
    const XmlNode* sv = n->child("simpleValue");
    const XmlNode* rn = n->child("restriction");
    if (!sv && !rn) {
      // Some producers put text directly.
      std::string t = n->trimmedText();
      if (!t.empty()) {
        out.present = true; out.isRestriction = false; out.simple = t;
      }
      return true;
    }
    if (sv) {
      out.present = true; out.isRestriction = false; out.simple = sv->trimmedText();
      return true;
    }
    out.present = true; out.isRestriction = true;
    return parseRestriction(*rn, out.restriction, err);
  }

  static bool parseFacet(const XmlNode& n, Facet& f, std::string& err) {
    static const std::vector<std::string> known = {"entity", "attribute", "classification", "property", "material", "partOf"};
    bool ok = false;
    for (const auto& k : known) if (n.tag == k) { ok = true; break; }
    if (!ok) { err = "unknown IDS facet <" + n.tag + ">"; return false; }
    if (n.tag == "entity") f.type = FacetType::Entity;
    else if (n.tag == "attribute") f.type = FacetType::Attribute;
    else if (n.tag == "classification") f.type = FacetType::Classification;
    else if (n.tag == "property") f.type = FacetType::Property;
    else if (n.tag == "material") f.type = FacetType::Material;
    else f.type = FacetType::PartOf;
    f.card = parseCard(n);
    f.dataType = n.attr("dataType");
    f.relation = n.attr("relation");
    // Entity and PartOf share name/predefinedType (PartOf nests them under <entity>).
    const XmlNode* entNode = &n;
    if (f.type == FacetType::PartOf) {
      if (const XmlNode* en = n.child("entity")) entNode = en;
    }
    if (f.type == FacetType::Entity || f.type == FacetType::PartOf) {
      if (!parseValueNode(entNode->child("name"), f.name, err)) return false;
      if (!parseValueNode(entNode->child("predefinedType"), f.predefined, err)) return false;
    } else {
      if (!parseValueNode(n.child("name"), f.name, err)) return false;
    }
    if (f.type == FacetType::Property) {
      if (!parseValueNode(n.child("propertySet"), f.propertySet, err)) return false;
      if (!parseValueNode(n.child("baseName"), f.baseName, err)) return false;
      if (!parseValueNode(n.child("value"), f.value, err)) return false;
    } else if (f.type == FacetType::Attribute) {
      if (!parseValueNode(n.child("value"), f.value, err)) return false;
    } else if (f.type == FacetType::Classification) {
      if (!parseValueNode(n.child("system"), f.system, err)) return false;
      if (!parseValueNode(n.child("value"), f.value, err)) return false;
    } else if (f.type == FacetType::Material) {
      if (!parseValueNode(n.child("value"), f.value, err)) return false;
    }
    return true;
  }
};

}  // namespace ifcbolt
