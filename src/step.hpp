// IDS-Bolt — ISO 10303-21 (STEP / IFC) high-performance parser.
// C++17, zero external dependencies. Deterministic, single-threaded, local.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#if (defined(__unix__) || defined(__APPLE__)) && !defined(__wasi__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "schema_tables.inc"

namespace ifcbolt {

static constexpr uint32_t kNoType = 0xFFFFFFFFu;
static constexpr uint32_t kNoAtom = 0xFFFFFFFFu;

enum VKind : uint8_t {
  V_NULL = 0,     // $
  V_DERIVED = 1,  // *
  V_REF = 2,      // #123
  V_STR = 3,      // 'text'
  V_REAL = 4,
  V_INT = 5,
  V_ENUM = 6,     // .SOMETHING.
  V_BOOL = 7,     // .T. / .F.
  V_LOGICAL = 8,  // .U.
  V_TYPED = 9,    // IFCLABEL(...)
  V_LIST = 10,    // (...)
};

struct Atom {
  uint8_t kind = V_NULL;
  uint8_t flag = 0;  // bool/logical value: 0 false, 1 true, 2 unknown
  uint32_t a = 0;
  uint32_t b = 0;
};

struct Entity {
  uint32_t type = kNoType;  // index into schema entity table
  uint32_t attrStart = 0;   // index into attrIdx
  uint16_t attrCount = 0;
  uint16_t flags = 0;
};

struct SchemaTables {
  const char* name;
  uint32_t entityCount;
  const char* const* entityNames;
  const int16_t* parent;
  const uint32_t* attrStart;
  const uint16_t* attrCount;
  const uint16_t* attrs;
};

inline const SchemaTables& schemaTables(int schema) {
  static const SchemaTables t[3] = {
      {kSchema0Name, kSchema0EntityCount, kSchema0EntityNames, kSchema0Parent, kSchema0AttrStart, kSchema0AttrCount, kSchema0Attrs},
      {kSchema1Name, kSchema1EntityCount, kSchema1EntityNames, kSchema1Parent, kSchema1AttrStart, kSchema1AttrCount, kSchema1Attrs},
      {kSchema2Name, kSchema2EntityCount, kSchema2EntityNames, kSchema2Parent, kSchema2AttrStart, kSchema2AttrCount, kSchema2Attrs},
  };
  return t[schema];
}

class Model {
 public:
  int schema = 1;  // 0=IFC2X3, 1=IFC4, 2=IFC4X3_ADD2
  std::string schemaId;  // canonical schema identifier: IFC2X3 / IFC4 / IFC4X3_ADD2
  std::vector<Entity> ents;        // indexed by STEP id
  std::vector<uint32_t> attrIdx;   // entity attr -> atom index
  std::vector<Atom> atoms;
  std::vector<uint32_t> listIdx;   // list atom -> direct child atom indices
  std::vector<double> nums;
  std::vector<char> strbuf;
  std::vector<std::string> typedNames;
  std::vector<std::vector<uint32_t>> instances;  // schema type -> entity ids
  std::vector<uint32_t> allInstances;
  std::vector<std::string> warnings;
  uint64_t ignoredEntities = 0;
  uint64_t bytesRead = 0;

  // Fast flat lookup tables (zero-allocation lookups during parsing).
  std::vector<std::string> entityNamesUpper;  // schema type id -> UPPERCASE name
  std::vector<uint32_t> typeSlots_;           // open-addressing: 0 empty, else type id + 1
  std::vector<uint32_t> typedSlots_;          // open-addressing: 0 empty, else typed name id + 1
  std::vector<uint32_t> attrNameSlots_;       // open-addressing: 0 empty, else attr name id + 1

  Model() { resetTables(); selectSchema("IFC4"); }

  static inline uint32_t hashBytes(const char* s, size_t n, bool foldUpper) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
      unsigned char c = static_cast<unsigned char>(s[i]);
      if (foldUpper && c >= 'a' && c <= 'z') c = static_cast<unsigned char>(c - 32);
      h ^= c;
      h *= 16777619u;
    }
    return h;
  }
  static inline uint32_t mix32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
  }

  void resetTables() {
    size_t cap = 1;
    while (cap < static_cast<size_t>(kAttrNameCount) * 2 + 1) cap <<= 1;
    attrNameSlots_.assign(cap, 0);
    for (uint32_t i = 0; i < kAttrNameCount; ++i) {
      const char* nm = kAttrNames[i];
      size_t len = std::strlen(nm);
      size_t m = cap - 1, pos = mix32(hashBytes(nm, len, false)) & m;
      while (attrNameSlots_[pos]) pos = (pos + 1) & m;
      attrNameSlots_[pos] = i + 1;
    }
  }

  void buildTypeHash() {
    const SchemaTables& st = tables();
    entityNamesUpper.resize(st.entityCount);
    size_t cap = 1;
    while (cap < static_cast<size_t>(st.entityCount) * 2 + 1) cap <<= 1;
    typeSlots_.assign(cap, 0);
    for (uint32_t i = 0; i < st.entityCount; ++i) {
      const char* src = st.entityNames[i];
      std::string& dst = entityNamesUpper[i];
      dst.resize(std::strlen(src));
      for (size_t j = 0; j < dst.size(); ++j) {
        unsigned char c = static_cast<unsigned char>(src[j]);
        dst[j] = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
      }
      size_t m = cap - 1, pos = mix32(hashBytes(dst.data(), dst.size(), false)) & m;
      while (typeSlots_[pos]) pos = (pos + 1) & m;
      typeSlots_[pos] = i + 1;
    }
  }

  void selectSchema(const std::string& raw) {
    std::string u;
    u.reserve(raw.size());
    for (char c : raw) u.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    if (u.find("IFC2X3") != std::string::npos) {
      schema = 0; schemaId = "IFC2X3";
    } else if (u.rfind("IFC4X3", 0) == 0) {
      schema = 2; schemaId = "IFC4X3_ADD2";
    } else if (u.rfind("IFC4", 0) == 0) {
      schema = 1; schemaId = "IFC4";
    } else {
      schema = 1; schemaId = "IFC4";
      warnings.push_back("Unknown FILE_SCHEMA '" + raw + "'; defaulting to IFC4 tables");
    }
    buildTypeHash();
  }

  uint32_t internTyped(const std::string& name) { return internTypedRaw(name.data(), name.size()); }

  // Interns a typed value name; ASCII-folded to uppercase. Raw input need not be NUL-terminated.
  uint32_t internTypedRaw(const char* s, size_t len) {
    if (typedSlots_.empty()) typedSlots_.assign(256, 0);
    if ((typedNames.size() + 1) * 2 > typedSlots_.size()) {
      size_t cap = typedSlots_.size() * 2;
      typedSlots_.assign(cap, 0);
      for (uint32_t id = 0; id < typedNames.size(); ++id) {
        const std::string& nm = typedNames[id];
        size_t m = cap - 1, pos = mix32(hashBytes(nm.data(), nm.size(), false)) & m;
        while (typedSlots_[pos]) pos = (pos + 1) & m;
        typedSlots_[pos] = id + 1;
      }
    }
    size_t m = typedSlots_.size() - 1, pos = mix32(hashBytes(s, len, true)) & m;
    while (uint32_t v = typedSlots_[pos]) {
      const std::string& nm = typedNames[v - 1];
      if (nm.size() == len) {
        size_t i = 0;
        for (; i < len; ++i) {
          unsigned char c = static_cast<unsigned char>(s[i]);
          if (c >= 'a' && c <= 'z') c = static_cast<unsigned char>(c - 32);
          if (nm[i] != static_cast<char>(c)) break;
        }
        if (i == len) return v - 1;
      }
      pos = (pos + 1) & m;
    }
    std::string nm(len, '\0');
    for (size_t i = 0; i < len; ++i) {
      unsigned char c = static_cast<unsigned char>(s[i]);
      nm[i] = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    }
    uint32_t id = static_cast<uint32_t>(typedNames.size());
    typedNames.push_back(std::move(nm));
    typedSlots_[pos] = id + 1;
    return id;
  }

  uint32_t typeIdOfRaw(const char* s, size_t len) const {
    size_t m = typeSlots_.size() - 1;
    size_t pos = mix32(hashBytes(s, len, true)) & m;
    while (uint32_t v = typeSlots_[pos]) {
      const std::string& nm = entityNamesUpper[v - 1];
      if (nm.size() == len) {
        size_t i = 0;
        for (; i < len; ++i) {
          unsigned char c = static_cast<unsigned char>(s[i]);
          if (c >= 'a' && c <= 'z') c = static_cast<unsigned char>(c - 32);
          if (nm[i] != static_cast<char>(c)) break;
        }
        if (i == len) return v - 1;
      }
      pos = (pos + 1) & m;
    }
    return kNoType;
  }

  const SchemaTables& tables() const { return schemaTables(schema); }

  uint32_t typeOf(uint32_t eid) const { return eid < ents.size() ? ents[eid].type : kNoType; }
  bool valid(uint32_t eid) const { return eid > 0 && eid < ents.size() && ents[eid].type != kNoType; }
  const char* typeName(uint32_t eid) const {
    if (!valid(eid)) return "";
    return tables().entityNames[ents[eid].type];
  }

  uint32_t atomCount(uint32_t eid) const { return eid < ents.size() ? ents[eid].attrCount : 0; }
  uint32_t attrAtomIndex(uint32_t eid, uint32_t i) const {
    if (eid >= ents.size() || i >= ents[eid].attrCount) return kNoAtom;
    return attrIdx[ents[eid].attrStart + i];
  }
  const Atom& atom(uint32_t idx) const { return atoms[idx]; }
  const Atom& attr(uint32_t eid, uint32_t i) const {
    static const Atom kEmptyAtom{};
    uint32_t ai = attrAtomIndex(eid, i);
    return ai == kNoAtom ? kEmptyAtom : atoms[ai];
  }
  uint32_t listItem(uint32_t atomIdx, uint32_t i) const { return listIdx[atoms[atomIdx].a + i]; }
  uint32_t listSize(uint32_t atomIdx) const { return atoms[atomIdx].b; }

  std::string_view sv(uint32_t off, uint32_t len) const { return std::string_view(strbuf.data() + off, len); }
  std::string_view atomText(const Atom& a) const { return sv(a.a, a.b); }

  // Unwraps typed value atoms.
  uint32_t unwrap(uint32_t atomIdx) const {
    const Atom& a = atoms[atomIdx];
    return a.kind == V_TYPED ? a.b : atomIdx;
  }

  bool isSubtype(uint32_t type, uint32_t ancestor) const {
    const auto& t = tables();
    while (type != kNoType) {
      if (type == ancestor) return true;
      int16_t p = t.parent[type];
      if (p < 0) break;
      type = static_cast<uint32_t>(p);
    }
    return false;
  }

  // Attribute lookup by name (explicit attributes only, including inherited; derived/inverse absent).
  int findAttrIndex(uint32_t eid, uint16_t attrName) const {
    if (!valid(eid)) return -1;
    const auto& t = tables();
    uint32_t ty = ents[eid].type;
    uint32_t start = t.attrStart[ty];
    uint16_t cnt = t.attrCount[ty];
    for (uint16_t i = 0; i < cnt; ++i) {
      if (t.attrs[start + i] == attrName) return i;
    }
    return -1;
  }

  int attrIdOfName(const char* s, size_t len) const {
    size_t m = attrNameSlots_.size() - 1;
    size_t pos = mix32(hashBytes(s, len, false)) & m;
    while (uint32_t v = attrNameSlots_[pos]) {
      const char* nm = kAttrNames[v - 1];
      if (std::strlen(nm) == len && std::memcmp(nm, s, len) == 0) return static_cast<int>(v - 1);
      pos = (pos + 1) & m;
    }
    return -1;
  }

  int findAttrIndexByName(uint32_t eid, std::string_view name) const {
    int id = attrIdOfName(name.data(), name.size());
    if (id < 0) return -1;
    return findAttrIndex(eid, static_cast<uint16_t>(id));
  }

  uint32_t typeIdOfName(std::string_view upperName) const {
    if (typeSlots_.empty()) return kNoType;
    size_t m = typeSlots_.size() - 1;
    size_t pos = mix32(hashBytes(upperName.data(), upperName.size(), false)) & m;
    while (uint32_t v = typeSlots_[pos]) {
      const std::string& nm = entityNamesUpper[v - 1];
      if (nm.size() == upperName.size() && std::memcmp(nm.data(), upperName.data(), nm.size()) == 0) return v - 1;
      pos = (pos + 1) & m;
    }
    return kNoType;
  }

  uint32_t countEntities() const { return static_cast<uint32_t>(allInstances.size()); }
};

class StepParser {
 public:
  explicit StepParser(Model& m) : m_(m) {}

  ~StepParser() {
#if (defined(__unix__) || defined(__APPLE__)) && !defined(__wasi__)
    if (mapped_) ::munmap(mapped_, mappedLen_);
#endif
  }

  // Configurable IFC input size guard. 0 disables the limit. Default: 200 MB.
  void setMaxBytes(uint64_t bytes) { maxBytes_ = bytes; }
  uint64_t maxBytes() const { return maxBytes_; }

  bool parseFile(const std::string& path, std::string& err) {
#if (defined(__unix__) || defined(__APPLE__)) && !defined(__wasi__)
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd >= 0) {
      struct stat st;
      if (::fstat(fd, &st) == 0 && st.st_size > 0) {
        if (!checkSize(static_cast<uint64_t>(st.st_size), err)) { ::close(fd); return false; }
        size_t sz = static_cast<size_t>(st.st_size);
        void* mp = ::mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0);
        ::close(fd);
        if (mp != MAP_FAILED) {
          mapped_ = mp; mappedLen_ = sz;
          data_ = static_cast<const char*>(mp); size_ = sz;
          bool ok = parseView(err);
          ::munmap(mp, sz); mapped_ = nullptr; mappedLen_ = 0; data_ = nullptr; size_ = 0;
          return ok;
        }
      } else {
        ::close(fd);
        if (st.st_size == 0) { err = "empty IFC file"; return false; }
      }
    }
#endif
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) { err = "cannot open IFC file: " + path; return false; }
    // 64-bit safe file sizing on every platform: _fseeki64/_ftelli64 on Windows,
    // fseeko/ftello (off_t) on POSIX/WASI; no 32-bit long fseek/ftell fallback.
#if defined(_WIN32)
    if (_fseeki64(f, 0, SEEK_END) != 0) { std::fclose(f); err = "cannot size IFC file"; return false; }
    long long sz = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END) != 0) { std::fclose(f); err = "cannot size IFC file"; return false; }
    off_t sz = ftello(f);
#endif
    if (sz < 0) { std::fclose(f); err = "cannot size IFC file"; return false; }
    if (sz == 0) { std::fclose(f); err = "empty IFC file"; return false; }
    if (!checkSize(static_cast<uint64_t>(sz), err)) { std::fclose(f); return false; }
    std::rewind(f);
    fallback_.resize(static_cast<size_t>(sz));
    size_t got = sz > 0 ? std::fread(&fallback_[0], 1, static_cast<size_t>(sz), f) : 0;
    std::fclose(f);
    if (got != static_cast<size_t>(sz)) { err = "cannot read IFC file"; return false; }
    data_ = fallback_.data(); size_ = fallback_.size();
    return parseView(err);
  }

  bool parseBuffer(std::string& err) {
    data_ = fallback_.data(); size_ = fallback_.size();
    return parseView(err);
  }

  // In-memory entry point (used by the WASM API and tests): zero-copy, the caller guarantees `bytes`
  // stays alive for the duration of this call. The Model copies every string it keeps into its own arena.
  bool parseBytes(const char* bytes, size_t len, std::string& err) {
    if (!bytes || len == 0) { err = "empty IFC file"; return false; }
    if (!checkSize(static_cast<uint64_t>(len), err)) return false;
    data_ = bytes; size_ = len;
    return parseView(err);
  }

  bool parseView(std::string& err) {
    m_.bytesRead = size_;
    n_ = size_;
    p_ = 0;
    // Skip UTF-8 BOM.
    if (n_ >= 3 && static_cast<unsigned char>(data_[0]) == 0xEF && static_cast<unsigned char>(data_[1]) == 0xBB &&
        static_cast<unsigned char>(data_[2]) == 0xBF) {
      p_ = 3;
    }
    // Locate FILE_SCHEMA and its first quoted argument.
    {
      size_t pos = findInsensitive(p_, "FILE_SCHEMA");
      if (pos == std::string::npos) { err = "missing FILE_SCHEMA in IFC header"; return false; }
      size_t q1 = findChar('\'', pos);
      if (q1 == std::string::npos) { err = "malformed FILE_SCHEMA"; return false; }
      size_t q2 = findChar('\'', q1 + 1);
      if (q2 == std::string::npos) { err = "malformed FILE_SCHEMA"; return false; }
      m_.selectSchema(std::string(data_ + q1 + 1, q2 - q1 - 1));
    }
    // Locate "DATA;" token (case-insensitive, word boundary) after header.
    size_t dataPos = findKeyword(p_, "DATA");
    if (dataPos == std::string::npos) { err = "missing DATA section"; return false; }
    p_ = dataPos + 4;
    skipWs();
    if (p_ >= n_ || data_[p_] != ';') {
      // Could be "DATA(...)" complex; not supported.
      err = "unsupported DATA section header";
      return false;
    }
    ++p_;
    m_.ents.clear();
    m_.ents.resize(1);  // id 0 unused
    m_.atoms.reserve(size_ / 14 + 1024);
    m_.attrIdx.reserve(size_ / 20 + 1024);
    m_.listIdx.reserve(size_ / 32 + 1024);
    m_.strbuf.reserve(size_ / 4 + 1024);
    m_.nums.reserve(size_ / 48 + 1024);
    scratch_.reserve(1024);
    bool sawEndsec = false;
    while (p_ < n_) {
      skipWs();
      if (p_ >= n_) break;
      if (data_[p_] == '#') {
        if (!parseEntity(err)) return false;
      } else if (startsWithKeyword("ENDSEC")) {
        sawEndsec = true;
        break;
      } else {
        err = "unexpected token in DATA section at offset " + std::to_string(p_);
        return false;
      }
    }
    if (!sawEndsec) { err = "missing ENDSEC in DATA section (truncated file?)"; return false; }
    buildInstances();
    return true;
  }

 private:
  Model& m_;
  size_t n_ = 0;
  size_t p_ = 0;
  uint32_t maxIdSeen_ = 0;
  std::vector<uint32_t> scratch_;
  int depth_ = 0;
  static constexpr int kMaxDepth = 256;
  std::string fallback_;
  const char* data_ = nullptr;
  size_t size_ = 0;
  void* mapped_ = nullptr;
  size_t mappedLen_ = 0;
  uint64_t maxBytes_ = 200ull * 1024ull * 1024ull;

  bool checkSize(uint64_t bytes, std::string& err) const {
    if (maxBytes_ != 0 && bytes > maxBytes_) {
      uint64_t limitMb = maxBytes_ / (1024ull * 1024ull);
      err = "IFC file too large: " + std::to_string(bytes) + " bytes exceeds the " + std::to_string(limitMb) +
            " MB limit (use --max-mb 0 to disable or raise the limit)";
      return false;
    }
    return true;
  }

  size_t findChar(char c, size_t from) const {
    if (from >= size_) return std::string::npos;
    const void* q = std::memchr(data_ + from, c, size_ - from);
    return q ? static_cast<size_t>(static_cast<const char*>(q) - data_) : std::string::npos;
  }
  size_t findSeq(const char* needle, size_t from) const {
    size_t len = std::strlen(needle);
    if (len == 0 || size_ < len) return std::string::npos;
    for (size_t i = from; i + len <= size_; ++i) {
      if (data_[i] == needle[0] && std::memcmp(data_ + i, needle, len) == 0) return i;
    }
    return std::string::npos;
  }

  static bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
  static char up(char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); }

  size_t findInsensitive(size_t from, const char* needle) const {
    size_t len = std::strlen(needle);
    if (len == 0 || n_ < len) return std::string::npos;
    for (size_t i = from; i + len <= n_; ++i) {
      size_t j = 0;
      while (j < len && up(data_[i + j]) == up(needle[j])) ++j;
      if (j == len) return i;
    }
    return std::string::npos;
  }

  size_t findKeyword(size_t from, const char* kw) const {
    size_t len = std::strlen(kw);
    for (size_t i = from; i + len <= n_; ++i) {
      if (up(data_[i]) != up(kw[0])) continue;
      if (i > 0 && (std::isalnum(static_cast<unsigned char>(data_[i - 1])) || data_[i - 1] == '_')) continue;
      size_t j = 1;
      while (j < len && up(data_[i + j]) == up(kw[j])) ++j;
      if (j != len) continue;
      size_t k = i + len;
      while (k < n_ && isSpace(data_[k])) ++k;
      if (k < n_ && (data_[k] == ';' || data_[k] == '(')) return i;
    }
    return std::string::npos;
  }

  bool startsWithKeyword(const char* kw) {
    size_t len = std::strlen(kw);
    if (p_ + len > n_) return false;
    for (size_t j = 0; j < len; ++j)
      if (up(data_[p_ + j]) != up(kw[j])) return false;
    return true;
  }

  void skipWs() {
    while (p_ < n_) {
      char c = data_[p_];
      if (isSpace(c)) { ++p_; continue; }
      if (c == '/' && p_ + 1 < n_ && data_[p_ + 1] == '*') {
        size_t e = findSeq("*/", p_ + 2);
        p_ = (e == std::string::npos) ? n_ : e + 2;
        continue;
      }
      break;
    }
  }

  bool parseEntity(std::string& err) {
    ++p_;  // '#'
    uint64_t id = 0;
    if (p_ >= n_ || !std::isdigit(static_cast<unsigned char>(data_[p_]))) { err = "malformed entity id"; return false; }
    while (p_ < n_ && std::isdigit(static_cast<unsigned char>(data_[p_]))) {
      id = id * 10 + static_cast<uint64_t>(data_[p_] - '0');
      if (id > 10000000ULL) { err = "entity id too large (limit 10M)"; return false; }
      ++p_;
    }
    skipWs();
    if (p_ >= n_ || data_[p_] != '=') { err = "expected '=' after entity id"; return false; }
    ++p_;
    skipWs();
    if (p_ < n_ && data_[p_] == '(') {
      // Complex entity instance, which must start with a type name, e.g. #1=(IFCFOO(...)IFCBAR(...));
      size_t q = p_ + 1;
      while (q < n_ && isSpace(data_[q])) ++q;
      if (q >= n_ || !(std::isalpha(static_cast<unsigned char>(data_[q])) || data_[q] == '_')) {
        err = "malformed complex entity instance";
        return false;
      }
      // Skip to terminating ");" and count as ignored.
      size_t e = findSeq(");", p_);
      if (e == std::string::npos) { err = "unterminated complex entity"; return false; }
      p_ = e + 2;
      ++m_.ignoredEntities;
      return true;
    }
    size_t ts = p_;
    while (p_ < n_ && (std::isalnum(static_cast<unsigned char>(data_[p_])) || data_[p_] == '_')) ++p_;
    if (p_ == ts) { err = "expected entity type name"; return false; }
    uint32_t typeId = m_.typeIdOfRaw(data_ + ts, p_ - ts);
    skipWs();
    if (p_ >= n_ || data_[p_] != '(') {
      err = "expected '(' for entity " + std::string(data_ + ts, p_ - ts);
      return false;
    }
    ++p_;

    if (id >= m_.ents.size()) m_.ents.resize(static_cast<size_t>(id) + 1);
    if (m_.ents[id].type != kNoType) m_.warnings.push_back("duplicate entity id #" + std::to_string(id));
    Entity& e = m_.ents[id];
    e.type = typeId;
    e.attrStart = static_cast<uint32_t>(m_.attrIdx.size());
    e.attrCount = 0;

    skipWs();
    if (p_ < n_ && data_[p_] == ')') {
      ++p_;
    } else {
      while (true) {
        skipWs();
        uint32_t ai = parseValue(err);
        if (!err.empty()) return false;
        m_.attrIdx.push_back(ai);
        ++e.attrCount;
        skipWs();
        if (p_ >= n_) { err = "unexpected EOF in entity arguments"; return false; }
        if (data_[p_] == ',') { ++p_; continue; }
        if (data_[p_] == ')') { ++p_; break; }
        err = std::string("expected ',' or ')' in entity arguments, got '") + data_[p_] + "'";
        return false;
      }
    }
    skipWs();
    if (p_ >= n_ || data_[p_] != ';') { err = "expected ';' after entity #" + std::to_string(id); return false; }
    ++p_;
    if (maxIdSeen_ < id) maxIdSeen_ = static_cast<uint32_t>(id);
    if (typeId == kNoType) { ++m_.ignoredEntities; }
    return true;
  }

  uint32_t pushAtom(const Atom& a) {
    m_.atoms.push_back(a);
    return static_cast<uint32_t>(m_.atoms.size() - 1);
  }

  // Parses a STEP string literal starting at opening quote; decodes escapes into strbuf.
  void parseString(std::string& err) {
    ++p_;  // opening quote
    uint32_t off = static_cast<uint32_t>(m_.strbuf.size());
    size_t seg = p_;
    auto flush = [&](size_t upto) {
      if (upto > seg) m_.strbuf.insert(m_.strbuf.end(), data_ + seg, data_ + upto);
    };
    auto emit = [&](char c) { m_.strbuf.push_back(c); };
    auto hexVal = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      return -1;
    };
    auto emitUtf8 = [&](uint32_t cp) {
      if (cp < 0x80) emit(static_cast<char>(cp));
      else if (cp < 0x800) {
        emit(static_cast<char>(0xC0 | (cp >> 6)));
        emit(static_cast<char>(0x80 | (cp & 0x3F)));
      } else if (cp < 0x10000) {
        emit(static_cast<char>(0xE0 | (cp >> 12)));
        emit(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        emit(static_cast<char>(0x80 | (cp & 0x3F)));
      } else {
        emit(static_cast<char>(0xF0 | (cp >> 18)));
        emit(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        emit(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        emit(static_cast<char>(0x80 | (cp & 0x3F)));
      }
    };
    while (p_ < n_) {
      char c = data_[p_];
      if (c == '\'') {
        if (p_ + 1 < n_ && data_[p_ + 1] == '\'') {
          flush(p_);
          emit('\'');
          p_ += 2;
          seg = p_;
          continue;
        }
        flush(p_);
        ++p_;
        lastStrOff_ = off;
        lastStrLen_ = static_cast<uint32_t>(m_.strbuf.size()) - off;
        return;
      }
      if (c == '\\' && p_ + 1 < n_) {
        flush(p_);
        char k = up(data_[p_ + 1]);
        if (k == '\\') { emit('\\'); p_ += 2; seg = p_; continue; }
        if (k == 'X' && p_ + 2 < n_) {
          char k2 = up(data_[p_ + 2]);
          if (k2 == '2' || k2 == '4') {
            // \X2\hhhh...\X0\  (UTF-16BE) or \X4\hhhhhhhh...\X0\ (UTF-32BE)
            int digits = (k2 == '2') ? 4 : 8;
            p_ += 3;
            if (p_ < n_ && data_[p_] == '\\') ++p_;
            std::vector<uint32_t> units;
            bool ok = true;
            while (p_ + 2 + digits <= n_ && data_[p_] != '\\') {
              uint32_t v = 0;
              for (int d = 0; d < digits; ++d) {
                int hv = hexVal(data_[p_ + d]);
                if (hv < 0) { ok = false; break; }
                v = (v << 4) | static_cast<uint32_t>(hv);
              }
              if (!ok) break;
              units.push_back(v);
              p_ += digits;
            }
            if (p_ + 4 <= n_ && data_[p_] == '\\' && up(data_[p_ + 1]) == 'X' && data_[p_ + 2] == '0' && data_[p_ + 3] == '\\')
              p_ += 4;
            // Combine UTF-16 surrogate pairs for X2.
            for (size_t i = 0; i < units.size(); ++i) {
              uint32_t cp = units[i];
              if (digits == 4 && cp >= 0xD800 && cp <= 0xDBFF && i + 1 < units.size() && units[i + 1] >= 0xDC00 &&
                  units[i + 1] <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (units[i + 1] - 0xDC00);
                ++i;
              }
              emitUtf8(cp);
            }
            seg = p_;
            continue;
          }
          if (k2 == '\\') {
            // \X\hh (ISO 8859-1 code point)
            p_ += 3;
            if (p_ + 2 <= n_) {
              int h1 = hexVal(data_[p_]), h2 = hexVal(data_[p_ + 1]);
              if (h1 >= 0 && h2 >= 0) { emitUtf8(static_cast<uint32_t>((h1 << 4) | h2)); p_ += 2; seg = p_; continue; }
            }
            seg = p_;
            continue;
          }
        }
        if (k == 'S' && p_ + 3 < n_ && data_[p_ + 2] == '\\') {
          // \S\c : ISO 8859-1 upper half
          unsigned char ch = static_cast<unsigned char>(data_[p_ + 3]);
          emitUtf8(static_cast<uint32_t>(ch + 128));
          p_ += 4;
          seg = p_;
          continue;
        }
        if (k == 'P' && p_ + 3 < n_ && data_[p_ + 2] == 'A' && data_[p_ + 3] == '\\') {
          // \PA\ page/alphabet switch: skip directive, content follows in current 8-bit set.
          p_ += 4;
          seg = p_;
          continue;
        }
        // Unknown escape: keep backslash and following char.
        emit('\\');
        emit(data_[p_ + 1]);
        p_ += 2;
        seg = p_;
        continue;
      }
      ++p_;
    }
    err = "unterminated string literal";
  }

  uint32_t parseValue(std::string& err) {
    skipWs();
    if (p_ >= n_) { err = "unexpected EOF in value"; return 0; }
    char c = data_[p_];
    if (c == '$') { ++p_; Atom a; a.kind = V_NULL; return pushAtom(a); }
    if (c == '*') { ++p_; Atom a; a.kind = V_DERIVED; return pushAtom(a); }
    if (c == '#') {
      ++p_;
      uint64_t id = 0;
      if (p_ >= n_ || !std::isdigit(static_cast<unsigned char>(data_[p_]))) { err = "malformed reference"; return 0; }
      while (p_ < n_ && std::isdigit(static_cast<unsigned char>(data_[p_]))) {
        id = id * 10 + static_cast<uint64_t>(data_[p_] - '0');
        if (id > 60000000ULL) { err = "reference id too large"; return 0; }
        ++p_;
      }
      Atom a; a.kind = V_REF; a.a = static_cast<uint32_t>(id);
      return pushAtom(a);
    }
    if (c == '\'') {
      parseString(err);
      if (!err.empty()) return 0;
      Atom a; a.kind = V_STR; a.a = lastStrOff_; a.b = lastStrLen_;
      return pushAtom(a);
    }
    if (c == '(') {
      if (depth_ >= kMaxDepth) { err = "list/aggregate nesting exceeds limit (" + std::to_string(kMaxDepth) + ")"; return 0; }
      ++depth_;
      ++p_;
      uint32_t holder = pushAtom(Atom{V_LIST, 0, 0, 0});
      size_t base = scratch_.size();
      skipWs();
      if (p_ < n_ && data_[p_] == ')') {
        ++p_;
      } else {
        while (true) {
          uint32_t child = parseValue(err);
          if (!err.empty()) { scratch_.resize(base); --depth_; return 0; }
          scratch_.push_back(child);
          skipWs();
          if (p_ >= n_) { err = "unterminated list"; scratch_.resize(base); --depth_; return 0; }
          if (data_[p_] == ',') { ++p_; continue; }
          if (data_[p_] == ')') { ++p_; break; }
          err = "expected ',' or ')' in list";
          scratch_.resize(base);
          --depth_;
          return 0;
        }
      }
      uint32_t start = static_cast<uint32_t>(m_.listIdx.size());
      uint32_t cnt = static_cast<uint32_t>(scratch_.size() - base);
      m_.listIdx.insert(m_.listIdx.end(), scratch_.begin() + static_cast<long>(base), scratch_.end());
      scratch_.resize(base);
      m_.atoms[holder].a = start;
      m_.atoms[holder].b = cnt;
      --depth_;
      return holder;
    }
    if (c == '.') {
      ++p_;
      size_t s = p_;
      while (p_ < n_ && data_[p_] != '.') ++p_;
      if (p_ >= n_) { err = "unterminated enumeration"; return 0; }
      size_t len = p_ - s;
      ++p_;  // closing '.'
      std::string e;
      e.reserve(len);
      for (size_t i = s; i < s + len; ++i) e.push_back(up(data_[i]));
      if (e == "T") { Atom a; a.kind = V_BOOL; a.flag = 1; return pushAtom(a); }
      if (e == "F") { Atom a; a.kind = V_BOOL; a.flag = 0; return pushAtom(a); }
      if (e == "U") { Atom a; a.kind = V_LOGICAL; a.flag = 2; return pushAtom(a); }
      uint32_t off = static_cast<uint32_t>(m_.strbuf.size());
      m_.strbuf.insert(m_.strbuf.end(), e.begin(), e.end());
      Atom a; a.kind = V_ENUM; a.a = off; a.b = static_cast<uint32_t>(e.size());
      return pushAtom(a);
    }
    if (c == '+' || c == '-' || c == '.' || std::isdigit(static_cast<unsigned char>(c))) {
      size_t s = p_;
      if (data_[p_] == '+' || data_[p_] == '-') ++p_;
      bool isReal = false;
      while (p_ < n_ && std::isdigit(static_cast<unsigned char>(data_[p_]))) ++p_;
      if (p_ < n_ && data_[p_] == '.') { isReal = true; ++p_; while (p_ < n_ && std::isdigit(static_cast<unsigned char>(data_[p_]))) ++p_; }
      if (p_ < n_ && (data_[p_] == 'e' || data_[p_] == 'E')) {
        isReal = true; ++p_;
        if (p_ < n_ && (data_[p_] == '+' || data_[p_] == '-')) ++p_;
        while (p_ < n_ && std::isdigit(static_cast<unsigned char>(data_[p_]))) ++p_;
      }
      size_t len = p_ - s;
      double d = 0.0;
      // Fast exact path: <=15 significant decimal digits, no exponent, |scale| <= 15.
      // Both mantissa and 10^k are exactly representable doubles, so one division is correctly rounded.
      bool fast = true;
      {
        size_t i = s;
        bool neg = false;
        if (i < p_ && (data_[i] == '+' || data_[i] == '-')) { neg = (data_[i] == '-'); ++i; }
        uint64_t mant = 0; int sig = 0; int frac = 0; bool dot = false;
        for (; i < p_; ++i) {
          char ch = data_[i];
          if (ch == '.') { dot = true; continue; }
          if (ch < '0' || ch > '9') { fast = false; break; }
          if (mant != 0 || ch != '0') { if (++sig > 15) { fast = false; break; } }
          mant = mant * 10 + static_cast<uint64_t>(ch - '0');
          if (dot) ++frac;
        }
        if (fast && frac <= 15) {
          static const double kPow10[16] = {1.0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
          d = static_cast<double>(mant);
          if (frac > 0) d /= kPow10[frac];
          if (neg) d = -d;
        } else {
          fast = false;
        }
      }
      if (!fast) {
        // Copy token to a small buffer and convert.
        char tmp[128];
        size_t clen = std::min<size_t>(len, sizeof(tmp) - 1);
        std::memcpy(tmp, data_ + s, clen);
        tmp[clen] = 0;
        d = std::strtod(tmp, nullptr);
      }
      m_.nums.push_back(d);
      Atom a; a.kind = isReal ? V_REAL : V_INT; a.a = static_cast<uint32_t>(m_.nums.size() - 1);
      return pushAtom(a);
    }
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
      // Typed value: IDENTIFIER(value)
      size_t s = p_;
      while (p_ < n_ && (std::isalnum(static_cast<unsigned char>(data_[p_])) || data_[p_] == '_')) ++p_;
      size_t nameLen = p_ - s;
      skipWs();
      if (p_ >= n_ || data_[p_] != '(') { err = "unexpected bare identifier in value: " + std::string(data_ + s, nameLen); return 0; }
      ++p_;
      uint32_t tn = m_.internTypedRaw(data_ + s, nameLen);
      uint32_t holder = pushAtom(Atom{V_TYPED, 0, tn, 0});
      skipWs();
      if (depth_ >= kMaxDepth) { err = "typed-value nesting exceeds limit"; return 0; }
      ++depth_;
      uint32_t inner = parseValue(err);
      --depth_;
      if (!err.empty()) return 0;
      skipWs();
      if (p_ >= n_ || data_[p_] != ')') { err = "expected ')' after typed value " + std::string(data_ + s, nameLen); return 0; }
      ++p_;
      m_.atoms[holder].b = inner;
      return holder;
    }
    err = std::string("unexpected character in value: '") + c + "'";
    return 0;
  }

  uint32_t lastStrOff_ = 0;
  uint32_t lastStrLen_ = 0;

  void buildInstances() {
    const SchemaTables& t = m_.tables();
    m_.instances.assign(t.entityCount, {});
    m_.allInstances.clear();
    m_.allInstances.reserve(m_.ents.size());
    for (uint32_t id = 1; id < m_.ents.size(); ++id) {
      uint32_t ty = m_.ents[id].type;
      if (ty == kNoType) continue;
      m_.instances[ty].push_back(id);
      m_.allInstances.push_back(id);
    }
  }
};

}  // namespace ifcbolt
