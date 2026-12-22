// IDS-Bolt — buildingSMART IDS 1.0 evaluator over the parsed IFC model.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <functional>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "ids.hpp"
#include "step.hpp"

namespace ifcbolt {

static inline std::string upStr(std::string s) { for (char& c : s) c = (char)std::toupper((unsigned char)c); return s; }
static inline std::string loStr(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }

struct Val {
  enum K : uint8_t { Empty, Str, Real, Int, Bool, Ref, List } k = Empty;
  std::string s;
  double d = 0.0;
  bool b = false;
  uint32_t ref = 0;
  std::string typed;
  bool logicalUnknown = false;
  std::vector<Val> list;
};
static inline Val vStr(const std::string& s) { Val v; v.k = Val::Str; v.s = s; return v; }
static inline Val vReal(double d) { Val v; v.k = Val::Real; v.d = d; return v; }
static inline Val vInt(double d) { Val v; v.k = Val::Int; v.d = d; return v; }
static inline Val vBool(bool b) { Val v; v.k = Val::Bool; v.b = b; return v; }

static Val valFromAtom(const Model& m, uint32_t ai) {
  Val out; uint32_t i = ai; bool haveTyped = false;
  if (i >= m.atoms.size()) return out;
  while (m.atoms[i].kind == V_TYPED) {
    if (!haveTyped) { out.typed = m.typedNames[m.atoms[i].a]; haveTyped = true; }
    i = m.atoms[i].b;
    if (i >= m.atoms.size()) return out;
  }
  const Atom& a = m.atoms[i];
  switch (a.kind) {
    case V_STR: out.k = Val::Str; out.s = std::string(m.sv(a.a, a.b)); break;
    case V_ENUM: out.k = Val::Str; out.s = std::string(m.sv(a.a, a.b)); break;
    case V_REAL: out.k = Val::Real; out.d = m.nums[a.a]; break;
    case V_INT: out.k = Val::Int; out.d = m.nums[a.a]; break;
    case V_BOOL: out.k = Val::Bool; out.b = a.flag != 0; break;
    case V_LOGICAL:
      if (a.flag == 2) { out.k = Val::Str; out.s = "UNKNOWN"; out.logicalUnknown = true; }
      else { out.k = Val::Bool; out.b = a.flag != 0; }
      break;
    case V_REF: out.k = Val::Ref; out.ref = a.a; break;
    case V_LIST:
      out.k = Val::List;
      for (uint32_t j = 0; j < a.b; ++j) out.list.push_back(valFromAtom(m, m.listIdx[a.a + j]));
      break;
    default: break;
  }
  return out;
}

static bool parseStrictDouble(const std::string& s, double& out) {
  const char* p = s.c_str();
  char* end = nullptr;
  double d = std::strtod(p, &end);
  if (end == p) return false;
  while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r') ++end;
  if (*end != 0) return false;
  out = d; return true;
}
static bool toDouble(const Val& v, double& out) {
  if (v.k == Val::Real || v.k == Val::Int) { out = v.d; return true; }
  if (v.k == Val::Str) return parseStrictDouble(v.s, out);
  return false;
}
static std::string pyFloatStr(double d) {
  if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e16) {
    std::ostringstream os; os << std::fixed << std::setprecision(1) << d; return os.str();
  }
  std::ostringstream os; os << std::setprecision(15) << d; return os.str();
}
static size_t utf8Len(const std::string& s) {
  size_t n = 0;
  for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
  return n;
}
static bool boolFromStr(const std::string& s, bool& out) {
  if (s == "true" || s == "1") { out = true; return true; }
  if (s == "false" || s == "0") { out = false; return true; }
  return false;
}
// Casts an IDS string to the type of the IFC value (IfcTester cast_to_value).
static bool castStrToVal(const std::string& from, const Val& target, Val& out) {
  if (target.k == Val::Real || target.k == Val::Int) {
    double d;
    if (!parseStrictDouble(from, d)) return false;
    out = vReal(d); return true;  // Python: casting to int targets float()
  }
  if (target.k == Val::Bool) { bool b; if (!boolFromStr(from, b)) return false; out = vBool(b); return true; }
  if (target.k == Val::Str) { out = vStr(from); return true; }
  return false;
}
// IDS equality tolerance: |x-v| <= (|v|+1)*1e-6 (official tolerance.md, closed bounds).
static inline bool isX(double value, double expected) {
  double tol = (std::fabs(expected) + 1.0) * 1.0e-6;
  return std::fabs(value - expected) <= tol + tol * 1e-9;
}
static bool pyValEq(const Val& a, const Val& b, bool tolerance) {
  if ((a.k == Val::Real || a.k == Val::Int) && (b.k == Val::Real || b.k == Val::Int)) {
    if (tolerance) return isX(a.d, b.d);
    return a.d == b.d;
  }
  if (a.k == Val::Bool && b.k == Val::Bool) return a.b == b.b;
  if (a.k == Val::Str && b.k == Val::Str) return a.s == b.s;
  if (a.k == Val::Ref && b.k == Val::Ref) return a.ref == b.ref;
  return false;
}

class Evaluator {
 public:
  Evaluator(const Model& m, const IdsDocument& doc, uint32_t maxFailures = 100)
      : m_(m), doc_(doc), maxFailures_(maxFailures), remainingFailures_(maxFailures) {
    size_t n = m.ents.size();
    matByE_.assign(n, 0); typeOfE_.assign(n, 0); containerOfE_.assign(n, 0);
    aggParentE_.assign(n, 0); nestParentE_.assign(n, 0); groupParentE_.assign(n, 0);
    voidedOfOpeningE_.assign(n, 0); filledVoidOfE_.assign(n, 0); adheredOfE_.assign(n, 0);
    indexedRefOf_.assign(n, 0);
    psetsByE_.reserve(16384); clsByE_.reserve(16384); extRefsMap_.reserve(2048);
    typedByMap_.reserve(4096); matPropsByMaterial_.reserve(2048);
    {
      const SchemaTables& tb = m_.tables();
      typeStripped_.resize(tb.entityCount);
      for (uint32_t t = 0; t < tb.entityCount; ++t) {
        std::string nm = m_.entityNamesUpper[t];
        for (const char* suf : {"TYPE", "STYLE"}) {
          size_t sl = std::strlen(suf);
          if (nm.size() > sl && nm.compare(nm.size() - sl, sl, suf) == 0) { nm.resize(nm.size() - sl); break; }
        }
        typeStripped_[t] = std::move(nm);
      }
    }
    buildIndex();
  }

  struct Failure {
    uint32_t stepId = 0;
    std::string guid, ifcType, facet, message;
  };
  struct SpecResult {
    std::string name, identifier;
    bool passed = true;
    bool invalid = false;
    long applicable = 0, failed = 0, total = 0;
    uint64_t totalFailures = 0;
    std::vector<Failure> failures;
  };
  struct Result {
    std::vector<SpecResult> specs;
    bool passed = true;
    size_t failedCount = 0;
    uint64_t totalFailures = 0;
    uint32_t failureLimit = 100;
    size_t returnedFailures = 0;
  };

  Result run() {
    Result res;
    res.passed = true;
    res.failureLimit = maxFailures_;
    for (const auto& sp : doc_.specifications) {
      SpecResult sr = validateSpec(sp);
      res.totalFailures += sr.totalFailures;
      res.returnedFailures += sr.failures.size();
      if (!sr.passed) { res.passed = false; ++res.failedCount; }
      res.specs.push_back(std::move(sr));
    }
    return res;
  }

 private:
  const Model& m_;
  const IdsDocument& doc_;
  uint32_t maxFailures_ = 100;
  uint32_t remainingFailures_ = 100;
  std::unordered_map<uint32_t, std::vector<uint32_t>> psetsByE_;
  std::unordered_map<uint32_t, std::vector<uint32_t>> clsByE_;
  std::unordered_map<uint32_t, std::vector<uint32_t>> extRefsMap_;
  std::vector<uint32_t> matByE_, typeOfE_, containerOfE_, aggParentE_, nestParentE_, groupParentE_;
  std::vector<uint32_t> voidedOfOpeningE_, filledVoidOfE_, adheredOfE_, indexedRefOf_;
  std::unordered_map<uint32_t, std::vector<uint32_t>> matAssocByType_;
  std::unordered_map<uint32_t, std::vector<uint32_t>> typedByMap_;
  std::unordered_map<uint32_t, std::vector<uint32_t>> matPropsByMaterial_;
  std::unordered_map<std::string, uint32_t> projectUnits_;
  std::unordered_map<std::string, std::regex> regexCache_;
  std::unordered_map<std::string, bool> regexBad_;
  std::vector<std::string> typeStripped_;  // schema type -> UPPERCASE name minus TYPE/STYLE suffix
  std::unordered_map<std::string, std::vector<uint32_t>> entityNameFilterCache_;

  const std::vector<uint32_t>& psetsFor(uint32_t eid) const {
    auto it = psetsByE_.find(eid);
    if (it != psetsByE_.end()) return it->second;
    static const std::vector<uint32_t> kEmpty;
    return kEmpty;
  }
  const std::vector<uint32_t>& clsFor(uint32_t eid) const {
    auto it = clsByE_.find(eid);
    if (it != clsByE_.end()) return it->second;
    static const std::vector<uint32_t> kEmpty;
    return kEmpty;
  }
  bool isA(uint32_t eid, const char* upperName) const {
    if (!m_.valid(eid)) return false;
    uint32_t t = m_.typeIdOfName(upperName);
    return t != kNoType && m_.isSubtype(m_.typeOf(eid), t);
  }
  bool isAId(uint32_t eid, uint32_t t) const {
    return t != kNoType && m_.valid(eid) && m_.isSubtype(m_.typeOf(eid), t);
  }
  // Iterates entity ids whose type is `target` or any subtype of it.
  template <typename Fn>
  void forSubtypeInstances(uint32_t target, Fn&& fn) const {
    if (target == kNoType) return;
    const SchemaTables& tb = m_.tables();
    for (uint32_t t = 0; t < tb.entityCount; ++t) {
      if (!m_.isSubtype(t, target)) continue;
      for (uint32_t e : m_.instances[t]) fn(e);
    }
  }
  uint32_t typeId(const char* n) const { return m_.typeIdOfName(n); }
  const std::string& clsOf(uint32_t eid) const {
    static const std::string kEmpty;
    if (!m_.valid(eid)) return kEmpty;
    return m_.entityNamesUpper[m_.typeOf(eid)];
  }
  static constexpr uint32_t kNoAtom = 0xFFFFFFFFu;

  uint32_t rawAttr(uint32_t eid, const char* name) const {
    int idx = m_.findAttrIndexByName(eid, name);
    if (idx < 0) return kNoAtom;
    return m_.attrAtomIndex(eid, (uint32_t)idx);
  }
  // Returns unwrapped atom index, or kNoAtom when missing/null/derived.
  uint32_t valAttr(uint32_t eid, const char* name) const {
    uint32_t ai = rawAttr(eid, name);
    if (ai == kNoAtom) return kNoAtom;
    while (m_.atom(ai).kind == V_TYPED) ai = m_.atom(ai).b;
    uint8_t k = m_.atom(ai).kind;
    if (k == V_NULL || k == V_DERIVED) return kNoAtom;
    return ai;
  }
  uint32_t refAttr(uint32_t eid, const char* name) const {
    uint32_t ai = valAttr(eid, name);
    if (ai == kNoAtom) return 0;
    const Atom& a = m_.atom(ai);
    return a.kind == V_REF ? a.a : 0;
  }
  std::string strAttr(uint32_t eid, const char* name) const {
    uint32_t ai = rawAttr(eid, name);
    if (ai == kNoAtom) return "";
    const Atom& a = m_.atom(ai);
    if (a.kind == V_STR || a.kind == V_ENUM) return std::string(m_.sv(a.a, a.b));
    if (a.kind == V_TYPED) { Val v = valFromAtom(m_, ai); if (v.k == Val::Str) return v.s; }
    return "";
  }
  uint32_t listAttr(uint32_t eid, const char* name) const {
    uint32_t ai = valAttr(eid, name);
    if (ai == kNoAtom) return kNoAtom;
    return m_.atom(ai).kind == V_LIST ? ai : kNoAtom;
  }
  std::vector<uint32_t> listRefs(uint32_t listAtom) const {
    std::vector<uint32_t> out;
    if (listAtom == kNoAtom) return out;
    const Atom& a = m_.atom(listAtom);
    if (a.kind != V_LIST) return out;
    for (uint32_t i = 0; i < a.b; ++i) {
      uint32_t k = m_.listIdx[a.a + i];
      while (m_.atom(k).kind == V_TYPED) k = m_.atom(k).b;
      if (m_.atom(k).kind == V_REF) out.push_back(m_.atom(k).a);
    }
    return out;
  }

  void addMatAssoc(uint32_t obj, uint32_t mat) { if (mat && !matByE_[obj]) matByE_[obj] = mat; }

  // ---- unit conversion ----
  static const std::unordered_map<std::string, std::string>& siTypeNames() {
    static const std::unordered_map<std::string, std::string> m = {
      {"ABSORBEDDOSEUNIT","GRAY"},{"AMOUNTOFSUBSTANCEUNIT","MOLE"},{"AREAUNIT","SQUARE_METRE"},{"DOSEEQUIVALENTUNIT","SIEVERT"},
      {"ELECTRICCAPACITANCEUNIT","FARAD"},{"ELECTRICCHARGEUNIT","COULOMB"},{"ELECTRICCONDUCTANCEUNIT","SIEMENS"},{"ELECTRICCURRENTUNIT","AMPERE"},
      {"ELECTRICRESISTANCEUNIT","OHM"},{"ELECTRICVOLTAGEUNIT","VOLT"},{"ENERGYUNIT","JOULE"},{"FORCEUNIT","NEWTON"},{"FREQUENCYUNIT","HERTZ"},
      {"ILLUMINANCEUNIT","LUX"},{"INDUCTANCEUNIT","HENRY"},{"LENGTHUNIT","METRE"},{"LUMINOUSFLUXUNIT","LUMEN"},{"LUMINOUSINTENSITYUNIT","CANDELA"},
      {"MAGNETICFLUXDENSITYUNIT","TESLA"},{"MAGNETICFLUXUNIT","WEBER"},{"MASSUNIT","GRAM"},{"PLANEANGLEUNIT","RADIAN"},{"POWERUNIT","WATT"},
      {"PRESSUREUNIT","PASCAL"},{"RADIOACTIVITYUNIT","BECQUEREL"},{"SOLIDANGLEUNIT","STERADIAN"},{"THERMODYNAMICTEMPERATUREUNIT","KELVIN"},
      {"TIMEUNIT","SECOND"},{"VOLUMEUNIT","CUBIC_METRE"},{"USERDEFINED","METRE"}};
    return m;
  }
  static double prefixMult(const std::string& p) {
    static const std::unordered_map<std::string, double> m = {
      {"EXA",1e18},{"PETA",1e15},{"TERA",1e12},{"GIGA",1e9},{"MEGA",1e6},{"KILO",1e3},{"HECTO",1e2},{"DECA",1e1},
      {"DECI",1e-1},{"CENTI",1e-2},{"MILLI",1e-3},{"MICRO",1e-6},{"NANO",1e-9},{"PICO",1e-12},{"FEMTO",1e-15},{"ATTO",1e-18}};
    auto it = m.find(p); return it == m.end() ? 1.0 : it->second;
  }
  static const std::unordered_map<std::string, double>& siConversions() {
    static const double PI = 3.14159265358979323846;
    static const std::unordered_map<std::string, double> m = {
      {"thou",0.0000254},{"inch",0.0254},{"foot",0.3048},{"yard",0.914},{"mile",1609},
      {"square thou",6.4516e-10},{"square inch",0.0006452},{"square foot",0.09290304},{"square yard",0.83612736},{"acre",4046.86},{"square mile",2588881},
      {"cubic thou",1.6387064e-14},{"cubic inch",0.00001639},{"cubic foot",0.02831684671168849},{"cubic yard",0.7636},{"cubic mile",4165509529},
      {"litre",0.001},{"fluid ounce uk",0.0000284130625},{"fluid ounce us",0.00002957353},{"pint uk",0.000568},{"pint us",0.000473},
      {"gallon uk",0.004546},{"gallon us",0.003785},{"degree",PI/180.0},{"ounce",0.02835},{"pound",0.454},{"ton uk",1016.0469088},
      {"ton us",907.18474},{"tonne",1000.0},{"lbf",4.4482216153},{"kip",4448.2216153},{"psi",6894.7572932},{"ksi",6894757.2932},
      {"minute",60},{"hour",3600},{"day",86400},{"btu",1055.056},{"fahrenheit",1.8}};
    return m;
  }
  static double unitConvert(double value, const std::string& fromPrefix, const std::string& fromUnit,
                            const std::string& toPrefix, const std::string& toUnit) {
    const auto& conv = siConversions();
    std::string fu = loStr(fromUnit), tu = loStr(toUnit);
    auto it = conv.find(fu);
    if (it != conv.end()) value *= it->second;
    else if (!fromPrefix.empty()) {
      double pm = prefixMult(fromPrefix); value *= pm;
      if (fromUnit.find("SQUARE") != std::string::npos) value *= pm;
      else if (fromUnit.find("CUBIC") != std::string::npos) { value *= pm; value *= pm; }
    }
    auto it2 = conv.find(tu);
    if (it2 != conv.end()) return value / it2->second;
    if (!toPrefix.empty()) {
      double pm = prefixMult(toPrefix); value /= pm;
      if (fromUnit.find("SQUARE") != std::string::npos) value /= pm;
      else if (fromUnit.find("CUBIC") != std::string::npos) { value /= pm; value /= pm; }
    }
    return value;
  }
  static std::string measureUnitType(const std::string& measure) {
    if (measure == "IFCNUMERICMEASURE") return "USERDEFINED";
    std::string s = measure;
    for (const char* tok : {"IFC", "MEASURE", "NON", "POSITIVE", "NEGATIVE"}) {
      size_t p = 0, l = std::strlen(tok);
      while ((p = s.find(tok, p)) != std::string::npos) { s.erase(p, l); }
    }
    return upStr(s) + "UNIT";
  }
  uint32_t projectUnitForMeasure(const std::string& measure) const {
    auto it = projectUnits_.find(measureUnitType(measure));
    return it == projectUnits_.end() ? 0 : it->second;
  }
  uint32_t unitForProp(uint32_t propE, const std::string& measure, const char* explicitAttr, bool isTable, bool defining) const {
    (void)isTable; (void)defining;
    uint32_t u = explicitAttr ? refAttr(propE, explicitAttr) : 0;
    if (u) return u;
    return measure.empty() ? 0 : projectUnitForMeasure(measure);
  }
  // Convert a numeric Val using an IFC unit entity (no-op if unit absent / unnamed / value non-numeric).
  void convertVal(Val& v, uint32_t unitE, bool massToKilo) const {
    if (!unitE || (v.k != Val::Real && v.k != Val::Int)) return;
    std::string uname = strAttr(unitE, "Name");
    if (uname.empty()) return;
    std::string utype = strAttr(unitE, "UnitType");
    auto it = siTypeNames().find(utype);
    if (it == siTypeNames().end()) return;
    std::string fromPrefix = strAttr(unitE, "Prefix");
    std::string toPrefix = (massToKilo && utype == "MASSUNIT") ? "KILO" : "";
    v.d = unitConvert(v.d, fromPrefix, uname, toPrefix, it->second);
    v.k = Val::Real;
  }

  // ---- value helpers ----
  bool regexMatch(const std::string& pattern, const std::string& s) {
    auto bad = regexBad_.find(pattern);
    if (bad != regexBad_.end()) return false;
    auto it = regexCache_.find(pattern);
    if (it == regexCache_.end()) {
#ifdef __wasi__
      // WASI build uses noeh libc++ (-fno-exceptions): malformed regexes cannot throw; the IDS
      // parser already validated the pattern, and a failed match returns false.
      std::regex re(pattern, std::regex::ECMAScript);
      it = regexCache_.emplace(pattern, std::move(re)).first;
#else
      try {
        std::regex re(pattern, std::regex::ECMAScript);
        it = regexCache_.emplace(pattern, std::move(re)).first;
      } catch (...) {
        regexBad_[pattern] = true; return false;
      }
#endif
    }
#ifdef __wasi__
    return std::regex_match(s, it->second);
#else
    try { return std::regex_match(s, it->second); } catch (...) { return false; }
#endif
  }
  bool pyEqTo(const Val& actual, const std::string& idsStr) const {
    // cast IDS simple string to the actual value's type and compare (Python ==)
    Val c;
    if (actual.k == Val::Int) {
      // Official IDS tests: integer IFC values require integer IDS literals ("42.0" / "42." must fail)
      double d;
      if (!parseStrictDouble(idsStr, d)) return false;
      // strict integer lexical form
      const char* p = idsStr.c_str();
      while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
      if (*p == '+' || *p == '-') ++p;
      if (*p < '0' || *p > '9') return false;
      while (*p >= '0' && *p <= '9') ++p;
      while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
      if (*p != 0) return false;
      return actual.d == d;
    }
    if (actual.k == Val::Real) {
      double d; if (!parseStrictDouble(idsStr, d)) return false;
      return isX(actual.d, d);
    }
    if (!castStrToVal(idsStr, actual, c)) return false;
    return pyValEq(actual, c, false);
  }
  bool restMatch(const Restriction& r, const Val& v) {
    if (v.k == Val::Empty) return false;
    // enumeration (cast each enum value to the type of the actual value)
    if (!r.enumerations.empty()) {
      bool any = false;
      for (const auto& e : r.enumerations) {
        if (v.k == Val::Str) { if (e == v.s) { any = true; break; } }
        else if (v.k == Val::Bool || v.k == Val::Int || v.k == Val::Real) {
          Val c;
          if (castStrToVal(e, v, c) && pyValEq(v, c, false)) { any = true; break; }
        }
      }
      if (!any) return false;
    }
    if (!r.patterns.empty()) {
      if (v.k != Val::Str) return false;
      bool any = false;
      for (const auto& p : r.patterns) if (regexMatch(p, v.s)) { any = true; break; }
      if (!any) return false;  // IDS spec: multiple patterns are OR
    }
    if (r.hasLength || r.hasMinLength || r.hasMaxLength) {
      long len = 0;
      if (v.k == Val::Str) len = (long)utf8Len(v.s);
      else if (v.k == Val::Real) len = (long)pyFloatStr(v.d).size();
      else if (v.k == Val::Int) len = (long)pyFloatStr(v.d).size();
      else if (v.k == Val::Bool) len = v.b ? 4 : 5;
      else return false;
      if (r.hasLength && len != r.length) return false;
      if (r.hasMinLength && len < r.minLength) return false;
      if (r.hasMaxLength && len > r.maxLength) return false;
    }
    if (!r.minInclusive.empty() || !r.maxInclusive.empty() || !r.minExclusive.empty() || !r.maxExclusive.empty()) {
      double x;
      if (!toDouble(v, x)) return false;
      for (double b : r.minInclusive) if (!(x >= b)) return false;
      for (double b : r.maxInclusive) if (!(x <= b)) return false;
      for (double b : r.minExclusive) if (!(x > b)) return false;
      for (double b : r.maxExclusive) if (!(x < b)) return false;
    }
    return true;
  }
  bool matchSimpleOrRestr(const SimpleOrRestriction& s, const Val& v) {
    if (!s.present) return true;
    if (s.isRestriction) return restMatch(s.restriction, v);
    return pyEqTo(v, s.simple);
  }
  bool matchStringField(const SimpleOrRestriction& s, const std::string& actual) {
    if (!s.present) return true;
    Val v = vStr(actual);
    if (s.isRestriction) return restMatch(s.restriction, v);
    return actual == s.simple;
  }


  uint32_t entityTypeOf(uint32_t eid) const {
    if (!m_.valid(eid)) return 0;
    if (isA(eid, "IFCTYPEOBJECT")) return eid;
    return typeOfE_[eid];
  }
  std::string predefinedTypeOf(uint32_t eid) const {
    uint32_t te = entityTypeOf(eid);
    if (te) {
      std::string pt = strAttr(te, "PredefinedType");
      if (pt == "USERDEFINED" || pt.empty()) {
        if (rawAttr(te, "ElementType") != kNoAtom) pt = strAttr(te, "ElementType");
        else pt = strAttr(te, "ProcessType");
      }
      if (!pt.empty() && pt != "NOTDEFINED") return pt;
    }
    std::string pt = strAttr(eid, "PredefinedType");
    if (pt == "USERDEFINED" || pt.empty()) pt = strAttr(eid, "ObjectType");
    return pt;
  }
  bool isUserdefinedType(uint32_t eid) const {
    uint32_t te = entityTypeOf(eid);
    if (te) {
      std::string pt = strAttr(te, "PredefinedType");
      if (pt == "USERDEFINED") return true;
      if (pt.empty()) {
        if (rawAttr(te, "ElementType") != kNoAtom) pt = strAttr(te, "ElementType");
        else pt = strAttr(te, "ProcessType");
        if (!pt.empty()) return true;
      }
      if (!pt.empty() && pt != "NOTDEFINED") return false;
    }
    std::string pt = strAttr(eid, "PredefinedType");
    if (pt == "USERDEFINED") return true;
    if (pt.empty()) return !strAttr(eid, "ObjectType").empty();
    return false;
  }

  void buildUnits() {
    uint32_t proj = 0;
    uint32_t t = typeId("IFCPROJECT");
    if (t != kNoType && t < m_.instances.size() && !m_.instances[t].empty()) proj = m_.instances[t][0];
    if (!proj) return;
    uint32_t uic = refAttr(proj, "UnitsInContext");
    if (!uic) return;
    uint32_t lst = listAttr(uic, "Units");
    for (uint32_t u : listRefs(lst)) {
      std::string ut = strAttr(u, "UnitType");
      if (!ut.empty() && projectUnits_.find(ut) == projectUnits_.end()) projectUnits_[ut] = u;
    }
  }

  void addRelObjects(uint32_t listAtom, const std::function<void(uint32_t)>& fn) const {
    for (uint32_t o : listRefs(listAtom)) fn(o);
  }

  void buildIndex() {
    buildUnits();
    auto addPsets = [&](uint32_t rel) {
      uint32_t ai = valAttr(rel, "RelatingPropertyDefinition");
      if (ai == kNoAtom) return;
      if (m_.atom(ai).kind == V_LIST) {
        for (uint32_t d : listRefs(ai)) addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { psetsByE_[o].push_back(d); });
      } else if (m_.atom(ai).kind == V_REF) {
        uint32_t d = m_.atom(ai).a;
        addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { psetsByE_[o].push_back(d); });
      }
    };
    auto forType = [&](const char* name, const std::function<void(uint32_t)>& fn) {
      uint32_t t = typeId(name);
      if (t == kNoType || t >= m_.instances.size()) return;
      for (uint32_t e : m_.instances[t]) fn(e);
    };
    forType("IFCRELDEFINESBYPROPERTIES", addPsets);
    forType("IFCRELDEFINESBYTYPE", [&](uint32_t rel) {
      uint32_t te = refAttr(rel, "RelatingType");
      if (!te) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) {
        if (!typeOfE_[o]) typeOfE_[o] = te;
        typedByMap_[te].push_back(o);
      });
    });
    forType("IFCRELASSOCIATESMATERIAL", [&](uint32_t rel) {
      uint32_t mat = refAttr(rel, "RelatingMaterial");
      if (!mat) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { addMatAssoc(o, mat); });
    });
    forType("IFCRELASSOCIATESCLASSIFICATION", [&](uint32_t rel) {
      uint32_t r = refAttr(rel, "RelatingClassification");
      if (!r) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { clsByE_[o].push_back(r); });
    });
    forType("IFCRELCONTAINEDINSPATIALSTRUCTURE", [&](uint32_t rel) {
      uint32_t st = refAttr(rel, "RelatingStructure");
      if (!st) return;
      addRelObjects(listAttr(rel, "RelatedElements"), [&](uint32_t o) { if (!containerOfE_[o]) containerOfE_[o] = st; });
    });
    forType("IFCRELAGGREGATES", [&](uint32_t rel) {
      uint32_t p = refAttr(rel, "RelatingObject");
      if (!p) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { if (!aggParentE_[o]) aggParentE_[o] = p; });
    });
    forType("IFCRELNESTS", [&](uint32_t rel) {
      uint32_t p = refAttr(rel, "RelatingObject");
      if (!p) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { if (!nestParentE_[o]) nestParentE_[o] = p; });
    });
    forType("IFCRELASSIGNSTOGROUP", [&](uint32_t rel) {
      uint32_t g = refAttr(rel, "RelatingGroup");
      if (!g) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { if (!groupParentE_[o]) groupParentE_[o] = g; });
    });
    forType("IFCRELVOIDSELEMENT", [&](uint32_t rel) {
      uint32_t b = refAttr(rel, "RelatingBuildingElement"), op = refAttr(rel, "RelatedOpeningElement");
      if (b && op && !voidedOfOpeningE_[op]) voidedOfOpeningE_[op] = b;
    });
    forType("IFCRELFILLSELEMENT", [&](uint32_t rel) {
      uint32_t op = refAttr(rel, "RelatingOpeningElement"), f = refAttr(rel, "RelatedBuildingElement");
      if (op && f && !filledVoidOfE_[f]) filledVoidOfE_[f] = op;
    });
    forType("IFCRELADHERESTOTELEMENT", [&](uint32_t rel) {
      uint32_t host = refAttr(rel, "RelatingElement");
      if (!host) return;
      addRelObjects(listAttr(rel, "RelatedSurfaceFeatures"), [&](uint32_t o) { if (!adheredOfE_[o]) adheredOfE_[o] = host; });
    });
    forType("IFCEXTERNALREFERENCERELATIONSHIP", [&](uint32_t rel) {
      uint32_t r = refAttr(rel, "RelatingReference");
      if (!r) return;
      addRelObjects(listAttr(rel, "RelatedResourceObjects"), [&](uint32_t o) { extRefsMap_[o].push_back(r); });
    });
    forType("IFCRELASSIGNSTOPRODUCT", [&](uint32_t rel) {
      uint32_t r = refAttr(rel, "RelatingProduct");
      if (!r) return;
      addRelObjects(listAttr(rel, "RelatedObjects"), [&](uint32_t o) { if (!indexedRefOf_[o]) indexedRefOf_[o] = r; });
    });
    // Type property sets (HasPropertySets exists only on IfcTypeObject and its subtypes).
    {
      uint32_t t = typeId("IFCTYPEOBJECT");
      if (t != kNoType) {
        int hp = m_.attrIdOfName("HasPropertySets", 15);
        forSubtypeInstances(t, [&](uint32_t eid) {
          if (hp >= 0) {
            int idx = m_.findAttrIndex(eid, (uint16_t)hp);
            if (idx >= 0) {
              uint32_t ai = m_.attrAtomIndex(eid, (uint32_t)idx);
              uint32_t l = ai;
              if (m_.atom(l).kind == V_TYPED) l = m_.atom(l).b;
              if (m_.atom(l).kind == V_LIST)
                for (uint32_t i = 0; i < m_.atom(l).b; ++i) {
                  uint32_t k = m_.listIdx[m_.atom(l).a + i];
                  while (m_.atom(k).kind == V_TYPED) k = m_.atom(k).b;
                  if (m_.atom(k).kind == V_REF) psetsByE_[eid].push_back(m_.atom(k).a);
                }
            }
          }
        });
      }
    }
    // Material / profile property sets (inverse Material / Profile attribute).
    {
      uint32_t mp = typeId("IFCMATERIALPROPERTIES");
      if (mp != kNoType) {
        forSubtypeInstances(mp, [&](uint32_t eid) {
          uint32_t mat = refAttr(eid, "Material");
          if (!mat) return;
          psetsByE_[mat].push_back(eid);
          if (isA(eid, "IFCEXTENDEDMATERIALPROPERTIES")) matPropsByMaterial_[mat].push_back(eid);
        });
      }
      uint32_t pp = typeId("IFCPROFILEPROPERTIES");
      if (pp != kNoType) {
        forSubtypeInstances(pp, [&](uint32_t eid) {
          uint32_t prof = refAttr(eid, "Profile");
          if (prof) psetsByE_[prof].push_back(eid);
        });
      }
    }
  }

  // ---------------- Entity facet ----------------
  bool nameMatchesClass(const SimpleOrRestriction& name, const std::string& clsUpper) {
    if (!name.present) return false;
    if (name.isRestriction) return restMatch(name.restriction, vStr(clsUpper));
    return name.simple == clsUpper;
  }
  bool entityMatches(uint32_t inst, const Facet& f) {
    const std::string& cls = clsOf(inst);
    bool pass = nameMatchesClass(f.name, cls);
    if (!pass && m_.schema == 0) {
      uint32_t te = entityTypeOf(inst);
      if (te && te != inst && nameMatchesClass(f.name, typeStripped_[m_.typeOf(te)])) pass = true;
    }
    if (pass && f.predefined.present) {
      if (!f.predefined.isRestriction && f.predefined.simple == "USERDEFINED") {
        pass = isUserdefinedType(inst);
      } else {
        std::string pt = predefinedTypeOf(inst);
        pass = matchStringField(f.predefined, pt);
      }
    }
    return pass;
  }

  std::vector<uint32_t> entityFilter(const Facet& f) {
    if (!f.name.present) return {};
    // Base candidate set (independent of <predefinedType>); cached by name/pattern.
    std::string cacheKey;
    if (!f.name.isRestriction) {
      cacheKey = "S|" + f.name.simple;
    } else if (!f.name.restriction.patterns.empty() && f.name.restriction.enumerations.empty() &&
               !f.name.restriction.hasLength && !f.name.restriction.hasMinLength && !f.name.restriction.hasMaxLength &&
               f.name.restriction.minInclusive.empty() && f.name.restriction.maxInclusive.empty() &&
               f.name.restriction.minExclusive.empty() && f.name.restriction.maxExclusive.empty()) {
      cacheKey = "P|";
      for (const auto& pat : f.name.restriction.patterns) { cacheKey += pat; cacheKey.push_back('\x1f'); }
    }
    const std::vector<uint32_t>* base = nullptr;
    if (!cacheKey.empty()) {
      auto it = entityNameFilterCache_.find(cacheKey);
      if (it != entityNameFilterCache_.end()) base = &it->second;
    }
    std::vector<uint32_t> computed;
    if (!base) {
      const SchemaTables& tb = m_.tables();
      if (!f.name.isRestriction && m_.schema != 0) {
        uint32_t t = m_.typeIdOfName(f.name.simple);
        if (t != kNoType && t < m_.instances.size()) computed = m_.instances[t];
      } else {
        uint32_t tidTypeProduct = m_.typeIdOfName("IFCTYPEPRODUCT");
        for (uint32_t t = 0; t < tb.entityCount; ++t) {
          const std::string& full = m_.entityNamesUpper[t];
          if (!nameMatchesClass(f.name, full)) continue;
          const auto& vec = m_.instances[t];
          computed.insert(computed.end(), vec.begin(), vec.end());
        }
        if (m_.schema == 0) {
          for (uint32_t t = 0; t < tb.entityCount; ++t) {
            if (tidTypeProduct == kNoType || !m_.isSubtype(t, tidTypeProduct)) continue;
            const std::string& derived = typeStripped_[t];
            if (derived == m_.entityNamesUpper[t]) continue;  // no TYPE/STYLE suffix
            if (!nameMatchesClass(f.name, derived)) continue;
            for (uint32_t te : m_.instances[t]) {
              auto it = typedByMap_.find(te);
              if (it != typedByMap_.end()) computed.insert(computed.end(), it->second.begin(), it->second.end());
            }
          }
          std::sort(computed.begin(), computed.end());
          computed.erase(std::unique(computed.begin(), computed.end()), computed.end());
        }
      }
      if (!cacheKey.empty()) base = &(entityNameFilterCache_[cacheKey] = computed);
      else base = &computed;
    }
    std::vector<uint32_t> out = *base;
    if (f.predefined.present) {
      std::vector<uint32_t> filtered;
      filtered.reserve(out.size());
      for (uint32_t e : out) if (entityMatches(e, f)) filtered.push_back(e);
      out.swap(filtered);
    }
    return out;
  }

  // ---------------- Attribute facet ----------------
  bool attrSingleVal(uint32_t inst, uint32_t attrIdx, Val& out) {
    uint32_t ai = m_.attrAtomIndex(inst, attrIdx);
    out = valFromAtom(m_, ai);
    if (out.k == Val::Str && out.logicalUnknown) return true;  // caller treats logical unknown as empty
    if (out.k == Val::List && out.list.empty()) { out = Val(); return true; }
    return true;
  }
  bool attrMatches(uint32_t inst, const Facet& f) {
    std::vector<Val> vals;
    if (!f.name.present) return false;
    if (!f.name.isRestriction) {
      // Exact attribute name; case-insensitive fallback.
      std::string want = f.name.simple;
      int idx = m_.findAttrIndexByName(inst, want);
      if (idx < 0) {
        std::string wu = upStr(want);
        const auto& tb = m_.tables();
        uint32_t ty = m_.typeOf(inst);
        uint32_t st = tb.attrStart[ty]; uint16_t cnt = tb.attrCount[ty];
        for (uint16_t i = 0; i < cnt; ++i) {
          if (upStr(kAttrNames[tb.attrs[st + i]]) == wu) { idx = i; break; }
        }
      }
      if (idx >= 0) { Val v; attrSingleVal(inst, (uint32_t)idx, v); vals.push_back(v); }
    } else {
      const auto& tb = m_.tables();
      uint32_t ty = m_.typeOf(inst);
      uint32_t st = tb.attrStart[ty]; uint16_t cnt = tb.attrCount[ty];
      for (uint16_t i = 0; i < cnt; ++i) {
        const char* an = kAttrNames[tb.attrs[st + i]];
        if (!an || !*an) continue;
        if (!restMatch(f.name.restriction, vStr(an))) continue;
        Val v; attrSingleVal(inst, (uint32_t)i, v); vals.push_back(v);
      }
    }
    auto isEmpty = [](const Val& v) {
      if (v.k == Val::Empty) return true;
      if (v.k == Val::Str && (v.s.empty() || v.logicalUnknown)) return true;
      if (v.k == Val::List && v.list.empty()) return true;
      return false;
    };
    if (vals.empty()) return f.card == Cardinality::Optional ? true : false;
    bool hasEmptyStr = false;
    for (const auto& v : vals) if (v.k == Val::Str && v.s.empty() && !v.logicalUnknown) hasEmptyStr = true;
    if (hasEmptyStr) return f.card == Cardinality::Prohibited ? true : false;  // empty string is falsey and never passes
    std::vector<Val> nonEmpty;
    for (const auto& v : vals) if (!isEmpty(v)) nonEmpty.push_back(v);
    if (nonEmpty.empty()) return f.card == Cardinality::Optional ? true : false;
    bool pass = true;
    if (f.value.present) {
      for (const auto& v : nonEmpty) {
        if (v.k == Val::Ref) { pass = false; break; }
        if (v.k == Val::List) { pass = false; break; }
        if (!matchSimpleOrRestr(f.value, v)) { pass = false; break; }
      }
    }
    if (f.card == Cardinality::Prohibited) return !pass;
    return pass;
  }

  // ---------------- Classification facet ----------------
  uint32_t classificationRoot(uint32_t ref) const {
    int guard = 0;
    while (ref && guard++ < 64) {
      if (isA(ref, "IFCCLASSIFICATION")) return ref;
      ref = refAttr(ref, "ReferencedSource");
    }
    return 0;
  }
  std::vector<uint32_t> clsLeaves(uint32_t inst) {
    if (!isA(inst, "IFCROOT")) {
      auto it = extRefsMap_.find(inst);
      if (it != extRefsMap_.end()) return it->second;
      return {};
    }
    std::vector<uint32_t> base;
    if (isA(inst, "IFCOBJECT")) {
      uint32_t te = typeOfE_[inst];
      if (te && te != inst) base = clsLeaves(te);
    }
    std::vector<uint32_t> occ = clsFor(inst);
    if (!base.empty()) {
      std::map<uint32_t, std::vector<uint32_t>> bySys;
      std::vector<uint32_t> order;
      for (uint32_t r : base) { uint32_t k = classificationRoot(r); if (!bySys.count(k)) order.push_back(k); bySys[k].push_back(r); }
      for (uint32_t r : occ) {
        uint32_t k = classificationRoot(r);
        if (!bySys.count(k)) order.push_back(k);
        bySys[k].clear(); bySys[k].push_back(r);
      }
      base.clear();
      for (uint32_t k : order) for (uint32_t r : bySys[k]) base.push_back(r);
    } else {
      base = occ;
    }
    return base;
  }
  bool classificationMatches(uint32_t inst, const Facet& f) {
    std::vector<uint32_t> leaves = clsLeaves(inst);
    std::vector<uint32_t> refs = leaves;
    for (uint32_t leaf : leaves) {
      uint32_t cur = leaf; int guard = 0;
      while (cur && !isA(cur, "IFCCLASSIFICATION") && guard++ < 64) {
        if (std::find(refs.begin(), refs.end(), cur) == refs.end()) refs.push_back(cur);
        cur = refAttr(cur, "ReferencedSource");
      }
    }
    bool pass = !refs.empty();
    if (!pass && f.card == Cardinality::Optional) return true;
    if (pass && f.value.present) {
      pass = false;
      for (uint32_t r : refs) {
        std::string ident = strAttr(r, "Identification");
        if (ident.empty() && rawAttr(r, "ItemReference") != kNoAtom) ident = strAttr(r, "ItemReference");
        if (matchStringField(f.value, ident)) { pass = true; break; }
      }
    }
    if (pass) {
      pass = false;
      if (f.system.present) {
        for (uint32_t r : refs) {
          uint32_t root = classificationRoot(r);
          if (!root) continue;
          std::string sysname = strAttr(root, "Name");
          if (matchStringField(f.system, sysname)) { pass = true; break; }
        }
      }
    }
    if (f.card == Cardinality::Prohibited) return !pass;
    return pass;
  }

  // ---------------- PartOf facet ----------------
  uint32_t parentOf(uint32_t e) const {
    if (containerOfE_[e]) return containerOfE_[e];
    if (aggParentE_[e]) return aggParentE_[e];
    if (nestParentE_[e]) return nestParentE_[e];
    if (filledVoidOfE_[e]) return filledVoidOfE_[e];
    if (voidedOfOpeningE_[e]) return voidedOfOpeningE_[e];
    if (adheredOfE_[e]) return adheredOfE_[e];
    return 0;
  }
  uint32_t containerOf(uint32_t e) const {
    int guard = 0;
    while (e && guard++ < 256) {
      if (containerOfE_[e]) return containerOfE_[e];
      e = parentOf(e);
    }
    return 0;
  }
  bool partOfEntityCheck(uint32_t parent, const Facet& f) {
    if (!f.predefined.present) return true;
    std::string pt = predefinedTypeOf(parent);
    return matchStringField(f.predefined, pt);
  }
  bool partOfMatches(uint32_t inst, const Facet& f) {
    std::string rel = upStr(f.relation);
    bool pass = false;
    if (rel.empty()) {
      if (!f.name.present) return f.card == Cardinality::Prohibited;
      uint32_t parent = parentOf(inst);
      int guard = 0;
      while (parent && guard++ < 256) {
        const std::string& cls = clsOf(parent);
        if (nameMatchesClass(f.name, cls)) {
          if (!f.predefined.present) { pass = true; break; }
          if (partOfEntityCheck(parent, f)) { pass = true; break; }
          break;
        }
        parent = parentOf(parent);
      }
    } else if (rel == "IFCRELAGGREGATES") {
      uint32_t agg = aggParentE_[inst];
      if (agg && f.name.present) {
        int guard = 0;
        while (agg && guard++ < 256) {
          if (nameMatchesClass(f.name, clsOf(agg))) {
            if (partOfEntityCheck(agg, f)) pass = true;
            break;
          }
          agg = aggParentE_[agg];
        }
      }
    } else if (rel == "IFCRELASSIGNSTOGROUP") {
      uint32_t g = groupParentE_[inst];
      if (g && f.name.present && nameMatchesClass(f.name, clsOf(g))) {
        pass = partOfEntityCheck(g, f);
      }
    } else if (rel == "IFCRELCONTAINEDINSPATIALSTRUCTURE") {
      uint32_t c = containerOf(inst);
      if (c && f.name.present && nameMatchesClass(f.name, clsOf(c))) {
        pass = partOfEntityCheck(c, f);
      }
    } else if (rel == "IFCRELNESTS") {
      uint32_t nest = nestParentE_[inst];
      if (nest && f.name.present) {
        int guard = 0;
        while (nest && guard++ < 256) {
          if (nameMatchesClass(f.name, clsOf(nest))) {
            if (partOfEntityCheck(nest, f)) pass = true;
            break;
          }
          nest = nestParentE_[nest];
        }
      }
    } else if (rel == "IFCRELVOIDSELEMENT IFCRELFILLSELEMENT") {
      uint32_t be = 0;
      if (isA(inst, "IFCOPENINGELEMENT")) be = voidedOfOpeningE_[inst];
      else { uint32_t op = filledVoidOfE_[inst]; if (op) be = voidedOfOpeningE_[op]; }
      if (be && f.name.present && nameMatchesClass(f.name, clsOf(be))) {
        pass = partOfEntityCheck(be, f);
      }
    } else {
      pass = false;
    }
    if (f.card == Cardinality::Prohibited) return !pass;
    return pass;
  }

  // ---------------- Property facet ----------------
  struct PVal {
    bool isList = false;
    Val scalar;
    std::vector<Val> list;
    std::string dataType;
  };
  enum PStatus { PS_OK = 0, PS_EMPTY, PS_UNSUPPORTED, PS_DATATYPE };

  static std::string quantityMeasure(const std::string& cls) {
    if (cls == "IFCQUANTITYLENGTH") return "IFCLENGTHMEASURE";
    if (cls == "IFCQUANTITYAREA") return "IFCAREAMEASURE";
    if (cls == "IFCQUANTITYVOLUME") return "IFCVOLUMEMEASURE";
    if (cls == "IFCQUANTITYWEIGHT") return "IFCMASSMEASURE";
    if (cls == "IFCQUANTITYTIME") return "IFCTIMEMEASURE";
    if (cls == "IFCQUANTITYCOUNT") return "IFCCOUNTMEASURE";
    if (cls == "IFCQUANTITYNUMBER") return "IFCNUMERICMEASURE";
    return "IFCREAL";
  }

  std::vector<uint32_t> propListOf(uint32_t psetE) const {
    const char* attr = nullptr;
    if (isA(psetE, "IFCPROPERTYSET")) attr = "HasProperties";
    else if (isA(psetE, "IFCELEMENTQUANTITY")) attr = "Quantities";
    else if (isA(psetE, "IFCEXTENDEDMATERIALPROPERTIES")) attr = "ExtendedProperties";
    else if (isA(psetE, "IFCMATERIALPROPERTIES") || isA(psetE, "IFCPROFILEPROPERTIES")) attr = "Properties";
    if (!attr) return {};
    uint32_t l = listAttr(psetE, attr);
    if (l == kNoAtom) return {};
    std::vector<uint32_t> out;
    const Atom& a = m_.atom(l);
    for (uint32_t i = 0; i < a.b; ++i) {
      uint32_t k = m_.listIdx[a.a + i];
      while (m_.atom(k).kind == V_TYPED) k = m_.atom(k).b;
      if (m_.atom(k).kind == V_REF) out.push_back(m_.atom(k).a);
    }
    return out;
  }

  int extractProp(uint32_t pe, const std::string& reqDataType, PVal& out) {
    std::string reqLo = loStr(reqDataType);
    auto checkDt = [&](const std::string& dt) -> bool {
      return reqLo.empty() || loStr(dt) == reqLo;
    };
    if (isA(pe, "IFCPROPERTYSINGLEVALUE")) {
      uint32_t ai = rawAttr(pe, "NominalValue");
      if (ai == kNoAtom) return PS_EMPTY;
      Val v = valFromAtom(m_, ai);
      if (v.k == Val::Empty || v.logicalUnknown || v.k == Val::Ref || (v.k == Val::Str && v.s.empty())) return PS_EMPTY;
      std::string dt = v.typed;
      out.dataType = dt;
      if (!checkDt(dt)) return PS_DATATYPE;
      uint32_t unit = refAttr(pe, "Unit");
      if (!unit) unit = projectUnitForMeasure(dt);
      convertVal(v, unit, true);
      out.scalar = v; out.isList = false;
      return PS_OK;
    }
    if (isA(pe, "IFCPHYSICALSIMPLEQUANTITY")) {
      if (m_.atomCount(pe) < 4) return PS_EMPTY;
      Val v = valFromAtom(m_, m_.attrAtomIndex(pe, 3));
      if (v.k == Val::Empty || v.k == Val::Ref) return PS_EMPTY;
      std::string dt = quantityMeasure(clsOf(pe));
      out.dataType = dt;
      if (!checkDt(dt)) return PS_DATATYPE;
      uint32_t unit = refAttr(pe, "Unit");
      if (!unit) unit = projectUnitForMeasure(dt);
      convertVal(v, unit, false);
      out.scalar = v; out.isList = false;
      return PS_OK;
    }
    if (isA(pe, "IFCPROPERTYENUMERATEDVALUE")) {
      uint32_t l = listAttr(pe, "EnumerationValues");
      if (l == kNoAtom) return PS_EMPTY;
      const Atom& a = m_.atom(l);
      std::vector<Val> vals;
      for (uint32_t i = 0; i < a.b; ++i) vals.push_back(valFromAtom(m_, m_.listIdx[a.a + i]));
      if (vals.empty()) return PS_EMPTY;
      std::string dt = vals[0].typed;
      out.dataType = dt;
      if (!checkDt(dt)) return PS_DATATYPE;
      out.list.clear();
      for (auto& v : vals) { v.typed.clear(); out.list.push_back(v); }
      out.isList = true;
      return PS_OK;
    }
    if (isA(pe, "IFCPROPERTYLISTVALUE")) {
      uint32_t l = listAttr(pe, "ListValues");
      if (l == kNoAtom) return PS_EMPTY;
      const Atom& a = m_.atom(l);
      std::vector<Val> vals;
      for (uint32_t i = 0; i < a.b; ++i) vals.push_back(valFromAtom(m_, m_.listIdx[a.a + i]));
      if (vals.empty()) return PS_EMPTY;
      std::string dt = vals[0].typed;
      out.dataType = dt;
      if (!checkDt(dt)) return PS_DATATYPE;
      uint32_t unit = refAttr(pe, "Unit");
      if (!unit) unit = projectUnitForMeasure(dt);
      out.list.clear();
      for (auto v : vals) { convertVal(v, unit, false); v.typed.clear(); out.list.push_back(v); }
      out.isList = true;
      return PS_OK;
    }
    if (isA(pe, "IFCPROPERTYBOUNDEDVALUE")) {
      std::vector<Val> vals;
      std::string dt;
      for (const char* an : {"UpperBoundValue", "LowerBoundValue", "SetPointValue"}) {
        uint32_t ai = rawAttr(pe, an);
        if (ai == kNoAtom) continue;
        Val v = valFromAtom(m_, ai);
        if (v.k == Val::Empty) continue;
        dt = v.typed; vals.push_back(v);
      }
      if (vals.empty()) return PS_EMPTY;
      out.dataType = dt;
      if (!checkDt(dt)) return PS_DATATYPE;
      uint32_t unit = refAttr(pe, "Unit");
      if (!unit) unit = projectUnitForMeasure(dt);
      out.list.clear();
      for (auto v : vals) { convertVal(v, unit, false); v.typed.clear(); out.list.push_back(v); }
      out.isList = true;
      return PS_OK;
    }
    if (isA(pe, "IFCPROPERTYTABLEVALUE")) {
      std::vector<Val> vals;
      std::string lastDt;
      int col = 0;
      for (const char* an : {"DefiningValues", "DefinedValues"}) {
        const char* un = col++ == 0 ? "DefiningUnit" : "DefinedUnit";
        uint32_t l = listAttr(pe, an);
        if (l == kNoAtom) continue;
        const Atom& a = m_.atom(l);
        std::vector<Val> colVals;
        for (uint32_t i = 0; i < a.b; ++i) colVals.push_back(valFromAtom(m_, m_.listIdx[a.a + i]));
        if (colVals.empty()) continue;
        lastDt = colVals[0].typed;
        if (!reqLo.empty() && loStr(lastDt) == reqLo) {
          uint32_t unit = refAttr(pe, un);
          if (!unit) unit = projectUnitForMeasure(lastDt);
          for (auto v : colVals) { convertVal(v, unit, false); v.typed.clear(); vals.push_back(v); }
        }
      }
      out.dataType = lastDt;
      if (vals.empty()) return PS_DATATYPE;
      out.list = vals; out.isList = true;
      return PS_OK;
    }
    return PS_UNSUPPORTED;
  }

  struct PItem { int status = PS_EMPTY; PVal pv; };

  std::vector<std::pair<std::string, PItem>> psetItems(uint32_t psetE, const std::string& reqDataType) {
    std::vector<std::pair<std::string, PItem>> items;
    if (isA(psetE, "IFCPREDEFINEDPROPERTYSET")) {
      const auto& tb = m_.tables();
      uint32_t ty = m_.typeOf(psetE);
      uint32_t st = tb.attrStart[ty]; uint16_t cnt = tb.attrCount[ty];
      for (uint16_t i = 4; i < cnt; ++i) {
        std::string nm = kAttrNames[tb.attrs[st + i]];
        if (nm.empty() || nm == "GlobalId" || nm == "OwnerHistory" || nm == "Name" || nm == "Description") continue;
        Val v = valFromAtom(m_, m_.attrAtomIndex(psetE, i));
        if (v.k == Val::Ref) continue;
        PItem it;
        if (v.k == Val::Empty || v.logicalUnknown) { it.status = PS_EMPTY; items.emplace_back(nm, it); continue; }
        it.status = PS_OK; it.pv.scalar = v; it.pv.isList = false;
        items.emplace_back(nm, it);
      }
      return items;
    }
    for (uint32_t pe : propListOf(psetE)) {
      std::string nm = strAttr(pe, "Name");
      PItem it;
      it.status = extractProp(pe, reqDataType, it.pv);
      items.emplace_back(nm, it);
    }
    return items;
  }

  std::vector<uint32_t> psetsOf(uint32_t eid) {
    std::vector<uint32_t> out;
    if (isA(eid, "IFCTYPEOBJECT")) {
      return psetsFor(eid);
    }
    if (m_.schema == 0 && isA(eid, "IFCMATERIAL")) {
      auto it = matPropsByMaterial_.find(eid);
      if (it != matPropsByMaterial_.end()) return it->second;
      return out;
    }
    if (isA(eid, "IFCMATERIALDEFINITION") || isA(eid, "IFCPROFILEDEF")) {
      return psetsFor(eid);
    }
    if (isA(eid, "IFCOBJECTDEFINITION")) {
      uint32_t te = typeOfE_[eid];
      if (te && te != eid) for (uint32_t d : psetsFor(te)) out.push_back(d);
      for (uint32_t d : psetsFor(eid)) out.push_back(d);
    }
    return out;
  }

  bool propValueMatches(const SimpleOrRestriction& req, const PVal& pv) {
    if (!req.present) return true;
    if (pv.isList) {
      if (pv.list.empty()) return false;
      if (req.isRestriction) {
        for (const auto& v : pv.list) if (restMatch(req.restriction, v)) return true;
        return false;
      }
      Val cast;
      if (!castStrToVal(req.simple, pv.list[0], cast)) return false;
      for (const auto& v : pv.list) if (pyValEq(v, cast, false)) return true;
      return false;
    }
    if (req.isRestriction) return restMatch(req.restriction, pv.scalar);
    return pyEqTo(pv.scalar, req.simple);
  }

  bool propertyMatches(uint32_t inst, const Facet& f) {
    std::vector<uint32_t> all = psetsOf(inst);
    std::map<std::string, std::vector<uint32_t>> byName;
    for (uint32_t d : all) {
      std::string nm = strAttr(d, "Name");
      if (nm.empty() && !isA(d, "IFCEXTENDEDMATERIALPROPERTIES")) continue;
      byName[nm].push_back(d);
    }
    std::vector<std::string> matchedNames;
    for (const auto& kv : byName) {
      if (!f.propertySet.present) continue;
      if (matchStringField(f.propertySet, kv.first)) matchedNames.push_back(kv.first);
    }
    if (matchedNames.empty()) return f.card == Cardinality::Optional ? true : false;
    auto propNameMatches = [&](const std::string& nm) -> bool {
      if (!f.baseName.present) return false;
      if (f.baseName.isRestriction) return restMatch(f.baseName.restriction, vStr(nm));
      return nm == f.baseName.simple;
    };
    bool pass = true;
    for (const auto& pn : matchedNames) {
      std::map<std::string, PItem> merged;
      for (uint32_t d : byName[pn]) {
        auto items = psetItems(d, f.dataType);
        for (auto& kv : items) merged[kv.first] = kv.second;
      }
      std::vector<PItem> selected;
      for (const auto& kv : merged) {
        if (kv.first.empty()) continue;  // empty property name never matches
        if (!propNameMatches(kv.first)) continue;
        if (kv.second.status == PS_OK) selected.push_back(kv.second);
        else if (kv.second.status == PS_DATATYPE) selected.push_back(kv.second);
        // PS_EMPTY / PS_UNSUPPORTED behave as missing values
      }
      if (selected.empty()) {
        if (f.card == Cardinality::Optional) return true;
        pass = false; break;
      }
      for (const auto& it : selected) {
        if (it.status == PS_DATATYPE) { pass = false; break; }
        if (f.value.present && !propValueMatches(f.value, it.pv)) { pass = false; break; }
      }
      if (!pass) break;
    }
    if (f.card == Cardinality::Prohibited) return !pass;
    return pass;
  }

  // ---------------- Material facet ----------------
  void addMatVals(std::vector<std::string>& vals, const std::string& s) const { vals.push_back(s); }
  bool materialMatches(uint32_t inst, const Facet& f) {
    uint32_t mat = matByE_[inst];
    if (!mat) {
      uint32_t te = typeOfE_[inst];
      if (te && te != inst) mat = matByE_[te];
    }
    if (mat) {
      if (isA(mat, "IFCMATERIALLAYERSETUSAGE")) { uint32_t x = refAttr(mat, "ForLayerSet"); if (x) mat = x; }
      else if (isA(mat, "IFCMATERIALPROFILESETUSAGE")) { uint32_t x = refAttr(mat, "ForProfileSet"); if (x) mat = x; }
    }
    if (!mat) return f.card == Cardinality::Optional ? true : false;
    bool pass = true;
    if (f.value.present) {
      std::vector<std::string> vals;
      auto add = [&](uint32_t e, const char* an) { std::string s = strAttr(e, an); if (!s.empty()) vals.push_back(s); };
      auto addItem = [&](uint32_t item) {
        add(item, "Name"); add(item, "Category");
        uint32_t mm = refAttr(item, "Material");
        if (mm) { add(mm, "Name"); add(mm, "Category"); }
      };
      if (isA(mat, "IFCMATERIAL")) { add(mat, "Name"); add(mat, "Category"); }
      else if (isA(mat, "IFCMATERIALLIST")) {
        for (uint32_t mm : listRefs(listAttr(mat, "Materials"))) { add(mm, "Name"); add(mm, "Category"); }
      } else if (isA(mat, "IFCMATERIALLAYERSET")) {
        add(mat, "LayerSetName");
        for (uint32_t item : listRefs(listAttr(mat, "MaterialLayers"))) addItem(item);
      } else if (isA(mat, "IFCMATERIALPROFILESET")) {
        add(mat, "Name");
        for (uint32_t item : listRefs(listAttr(mat, "MaterialProfiles"))) addItem(item);
      } else if (isA(mat, "IFCMATERIALCONSTITUENTSET")) {
        add(mat, "Name");
        for (uint32_t item : listRefs(listAttr(mat, "MaterialConstituents"))) addItem(item);
      } else {
        return f.card == Cardinality::Prohibited;
      }
      pass = false;
      for (const auto& s : vals) if (matchStringField(f.value, s)) { pass = true; break; }
    }
    if (f.card == Cardinality::Prohibited) return !pass;
    return pass;
  }

  // ---------------- Facet dispatch & specification validation ----------------
  bool facetHolds(uint32_t inst, const Facet& f) {
    switch (f.type) {
      case FacetType::Entity: return entityMatches(inst, f);
      case FacetType::Attribute: return attrMatches(inst, f);
      case FacetType::Classification: return classificationMatches(inst, f);
      case FacetType::Property: return propertyMatches(inst, f);
      case FacetType::Material: return materialMatches(inst, f);
      case FacetType::PartOf: return partOfMatches(inst, f);
    }
    return false;
  }
  static const char* facetName(FacetType t) {
    switch (t) {
      case FacetType::Entity: return "entity";
      case FacetType::Attribute: return "attribute";
      case FacetType::Classification: return "classification";
      case FacetType::Property: return "property";
      case FacetType::Material: return "material";
      case FacetType::PartOf: return "partOf";
    }
    return "facet";
  }
  bool isBroadphaseClass(uint32_t eid, const Facet& f) const {
    if (f.type == FacetType::Classification || f.type == FacetType::Material) return isA(eid, "IFCOBJECTDEFINITION");
    if (f.type == FacetType::Property)
      return isA(eid, "IFCOBJECTDEFINITION") || (m_.schema != 0 && (isA(eid, "IFCMATERIALDEFINITION") || isA(eid, "IFCPROFILEDEF")));
    return true;  // Attribute / PartOf
  }
  std::vector<uint32_t> broadphase(const Facet& f) {
    std::vector<uint32_t> out;
    auto tryAdd = [&](uint32_t e) {
      if (!m_.valid(e) || !isBroadphaseClass(e, f)) return;
      if (facetHolds(e, f)) out.push_back(e);
    };
    // Index-driven candidate generation for required/prohibited facets. This preserves the
    // exact facet semantics while avoiding a full scan of unrelated instances.
    if (f.type == FacetType::Classification && f.card != Cardinality::Optional) {
      std::vector<uint32_t> cand;
      cand.reserve(clsByE_.size() * 2 + 8);
      for (const auto& kv : clsByE_) {
        cand.push_back(kv.first);
        auto it = typedByMap_.find(kv.first);
        if (it != typedByMap_.end()) cand.insert(cand.end(), it->second.begin(), it->second.end());
      }
      std::sort(cand.begin(), cand.end());
      cand.erase(std::unique(cand.begin(), cand.end()), cand.end());
      for (uint32_t e : cand) tryAdd(e);
      return out;
    }
    if (f.type == FacetType::Property && f.card != Cardinality::Optional) {
      std::vector<uint32_t> cand;
      for (const auto& kv : psetsByE_) {
        bool nm = !f.propertySet.present;
        if (!nm) {
          for (uint32_t d : kv.second) {
            std::string dn = strAttr(d, "Name");
            if (dn.empty() && !isA(d, "IFCEXTENDEDMATERIALPROPERTIES")) continue;
            if (matchStringField(f.propertySet, dn)) { nm = true; break; }
          }
        }
        if (!nm) continue;
        cand.push_back(kv.first);
        auto it = typedByMap_.find(kv.first);
        if (it != typedByMap_.end()) cand.insert(cand.end(), it->second.begin(), it->second.end());
      }
      std::sort(cand.begin(), cand.end());
      cand.erase(std::unique(cand.begin(), cand.end()), cand.end());
      for (uint32_t e : cand) tryAdd(e);
      return out;
    }
    if (f.type == FacetType::Material && f.card != Cardinality::Optional) {
      for (uint32_t e : m_.allInstances) {
        if (!matByE_[e]) continue;
        tryAdd(e);
        auto it = typedByMap_.find(e);
        if (it != typedByMap_.end()) for (uint32_t o : it->second) tryAdd(o);
      }
      return out;
    }
    for (uint32_t e : m_.allInstances) {
      if (!m_.valid(e) || !isBroadphaseClass(e, f)) continue;
      if (facetHolds(e, f)) out.push_back(e);
    }
    return out;
  }

  // GlobalId (IFC GUID) of an IfcRoot instance: first STEP attribute string of 22 characters.
  // Returns "" for non-IfcRoot entities, non-string/missing first attributes, or malformed GUIDs.
  std::string guidOf(uint32_t eid) const {
    const uint32_t kRootType = m_.typeIdOfName("IFCROOT");
    if (kRootType == kNoType || !m_.valid(eid) || !m_.isSubtype(m_.typeOf(eid), kRootType)) return "";
    uint32_t ai = m_.attrAtomIndex(eid, 0);
    if (ai == kNoAtom || ai >= m_.atoms.size()) return "";
    while (m_.atoms[ai].kind == V_TYPED) {
      ai = m_.atoms[ai].b;
      if (ai >= m_.atoms.size()) return "";
    }
    const Atom& a = m_.atoms[ai];
    if (a.kind != V_STR) return "";
    std::string g(m_.sv(a.a, a.b));
    return g.size() == 22 ? g : "";
  }

  SpecResult validateSpec(const Specification& sp) {
    SpecResult sr;
    sr.name = sp.name; sr.identifier = sp.identifier;
    sr.passed = true;
    auto recordFailure = [&](uint32_t stepId, const std::string& facet, const std::string& message) {
      ++sr.totalFailures;
      if (maxFailures_ != 0 && remainingFailures_ == 0) return;
      if (maxFailures_ != 0) --remainingFailures_;
      Failure f;
      f.stepId = stepId;
      f.guid = stepId ? guidOf(stepId) : std::string();
      f.ifcType = stepId ? std::string(m_.typeName(stepId)) : std::string();
      f.facet = facet;
      f.message = message;
      sr.failures.push_back(std::move(f));
    };
    if (!sp.hasApplicability) {
      sr.passed = false; sr.invalid = true;
      recordFailure(0, "specification", "invalid IDS: specification has no <applicability>");
    }
    if (sp.minOccurs == 0 && sp.maxOccurs == 0 && !sp.requirements.empty()) {
      sr.passed = false; sr.invalid = true;
      recordFailure(0, "specification", "invalid IDS: prohibited specification (minOccurs=0, maxOccurs=0) must not declare <requirements>");
      return sr;
    }
    bool haveElements = false;
    std::vector<uint32_t> elements;
    for (const auto& f : sp.applicability) {
      if (!haveElements) {
        if (f.type == FacetType::Entity) elements = entityFilter(f);
        else elements = broadphase(f);  // broadphase applies isBroadphaseClass + facetHolds
        haveElements = true;
      } else {
        std::vector<uint32_t> filtered;
        filtered.reserve(elements.size());
        for (uint32_t e : elements) if (facetHolds(e, f)) filtered.push_back(e);
        elements.swap(filtered);
      }
    }
    std::vector<uint32_t> applicable = std::move(elements);
    sr.applicable = (long)applicable.size();
    sr.total = (long)applicable.size();
    if (sp.maxOccurs == 0) {
      if (!applicable.empty()) {
        sr.passed = false;
        sr.failed = (long)applicable.size();
        for (uint32_t e : applicable) {
          recordFailure(e, "specification",
                        "prohibited specification: applicable element #" + std::to_string(e) + " " + m_.typeName(e) + " matched");
        }
      }
      return sr;
    }
    long failedElems = 0;
    for (uint32_t e : applicable) {
      bool elemOk = true;
      for (const auto& rf : sp.requirements) {
        if (!facetHolds(e, rf)) {
          elemOk = false;
          std::string msg = std::string(facetName(rf.type)) + " requirement failed";
          msg += " on #" + std::to_string(e) + " " + m_.typeName(e);
          if (!rf.value.present || rf.type == FacetType::Property) {
            msg += " [";
            if (rf.type == FacetType::Property) msg += "pset='" + (rf.propertySet.isRestriction ? std::string("<restriction>") : rf.propertySet.simple) + "' baseName='" + (rf.baseName.isRestriction ? std::string("<restriction>") : rf.baseName.simple) + "'";
            msg += "]";
          }
          recordFailure(e, facetName(rf.type), msg);
        }
      }
      if (!elemOk) ++failedElems;
    }
    sr.failed = failedElems;
    if (sp.minOccurs != 0 && applicable.empty()) {
      sr.passed = false;
      recordFailure(0, "specification",
                    "required specification (" + std::to_string(sp.minOccurs) + ".." +
                        (sp.maxOccurs < 0 ? std::string("unbounded") : std::to_string(sp.maxOccurs)) +
                        "): no applicable element found");
    } else if (failedElems > 0) {
      sr.passed = false;
    }
    return sr;
  }
};

}  // namespace ifcbolt
