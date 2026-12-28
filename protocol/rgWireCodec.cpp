#include "rgWireCodec.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace w2sdl
{

namespace
{

constexpr uint32_t kWireVersion = 1;
constexpr size_t kMaxStringBytes = 16u * 1024u * 1024u;
constexpr size_t kMaxArrayElems = 64u * 1024u * 1024u;

class BinWriter
{
public:
  void writeBytes(const void* ptr, size_t n)
  {
    const auto* p = static_cast<const uint8_t*>(ptr);
    buf.insert(buf.end(), p, p + n);
  }

  void writeU8(uint8_t v) { buf.push_back(v); }

  void writeU32(uint32_t v)
  {
    uint8_t b[4] = {
      static_cast<uint8_t>(v & 0xFFu),
      static_cast<uint8_t>((v >> 8) & 0xFFu),
      static_cast<uint8_t>((v >> 16) & 0xFFu),
      static_cast<uint8_t>((v >> 24) & 0xFFu)
    };
    writeBytes(b, 4);
  }

  void writeI32(int32_t v) { writeU32(static_cast<uint32_t>(v)); }

  void writeI64(int64_t v)
  {
    const uint64_t u = static_cast<uint64_t>(v);
    uint8_t b[8];
    for (int i = 0; i < 8; ++i) {
      b[i] = static_cast<uint8_t>((u >> (8 * i)) & 0xFFu);
    }
    writeBytes(b, 8);
  }

  void writeF32(float v)
  {
    uint32_t u = 0;
    std::memcpy(&u, &v, sizeof(u));
    writeU32(u);
  }

  void writeF64(double v)
  {
    uint64_t u = 0;
    std::memcpy(&u, &v, sizeof(u));
    writeI64(static_cast<int64_t>(u));
  }

  void writeString(const std::string& s)
  {
    writeU32(static_cast<uint32_t>(s.size()));
    if (!s.empty()) {
      writeBytes(s.data(), s.size());
    }
  }

  void writeF32Vec(const std::vector<float>& vec)
  {
    writeU32(static_cast<uint32_t>(vec.size()));
    for (float f : vec) writeF32(f);
  }

  std::vector<uint8_t> buf;
};

class BinReader
{
public:
  BinReader(const uint8_t* ptr, size_t len) : myData(ptr), mySize(len) {}

  bool has(size_t n) const { return myPos <= mySize && n <= (mySize - myPos); }
  bool atEnd() const { return myPos == mySize; }

  bool readBytes(void* dst, size_t n)
  {
    if (!has(n)) return false;
    if (n > 0) {
      std::memcpy(dst, myData + myPos, n);
      myPos += n;
    }
    return true;
  }

  bool readU8(uint8_t& v)
  {
    if (!has(1)) return false;
    v = myData[myPos++];
    return true;
  }

  bool readU32(uint32_t& v)
  {
    uint8_t b[4];
    if (!readBytes(b, 4)) return false;
    v = static_cast<uint32_t>(b[0]) |
        (static_cast<uint32_t>(b[1]) << 8) |
        (static_cast<uint32_t>(b[2]) << 16) |
        (static_cast<uint32_t>(b[3]) << 24);
    return true;
  }

  bool readI32(int32_t& v)
  {
    uint32_t u = 0;
    if (!readU32(u)) return false;
    v = static_cast<int32_t>(u);
    return true;
  }

  bool readI64(int64_t& v)
  {
    uint8_t b[8];
    if (!readBytes(b, 8)) return false;
    uint64_t u = 0;
    for (int i = 0; i < 8; ++i) {
      u |= static_cast<uint64_t>(b[i]) << (8 * i);
    }
    v = static_cast<int64_t>(u);
    return true;
  }

  bool readF32(float& v)
  {
    uint32_t u = 0;
    if (!readU32(u)) return false;
    std::memcpy(&v, &u, sizeof(v));
    return true;
  }

  bool readF64(double& v)
  {
    int64_t u64 = 0;
    if (!readI64(u64)) return false;
    uint64_t u = static_cast<uint64_t>(u64);
    std::memcpy(&v, &u, sizeof(v));
    return true;
  }

  bool readString(std::string& out)
  {
    uint32_t len = 0;
    if (!readU32(len)) return false;
    if (len > kMaxStringBytes || !has(len)) return false;
    out.resize(len);
    if (len > 0) {
      std::memcpy(out.data(), myData + myPos, len);
      myPos += len;
    }
    return true;
  }

  bool readF32Vec(std::vector<float>& out, size_t maxAllowed = kMaxArrayElems)
  {
    uint32_t n = 0;
    if (!readU32(n)) return false;
    if (n > maxAllowed || !has(static_cast<size_t>(n) * 4)) return false;
    out.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
      if (!readF32(out[i])) return false;
    }
    return true;
  }

private:
  const uint8_t* myData = nullptr;
  size_t mySize = 0;
  size_t myPos = 0;
};

void writeColor(BinWriter& w, const RgColor& c)
{
  w.writeU8(c.r);
  w.writeU8(c.g);
  w.writeU8(c.b);
  w.writeU8(c.a);
}

bool readColor(BinReader& r, RgColor& c)
{
  return r.readU8(c.r) && r.readU8(c.g) && r.readU8(c.b) && r.readU8(c.a);
}

void writeUnitTransform(BinWriter& w, const RgUnitTransform& ut)
{
  w.writeU8(ut.valid ? 1 : 0);
  w.writeF64(ut.slope);
  w.writeF64(ut.intercept);
}

bool readUnitTransform(BinReader& r, RgUnitTransform& ut)
{
  uint8_t v = 0;
  if (!r.readU8(v) || !r.readF64(ut.slope) || !r.readF64(ut.intercept)) return false;
  ut.valid = (v != 0);
  return true;
}

void writeColorMap(BinWriter& w, const std::shared_ptr<RgColorMap>& cm)
{
  if (!cm) {
    w.writeU8(0);
    return;
  }
  w.writeU8(1);
  w.writeString(cm->name);
  w.writeString(cm->unit);
  w.writeU8(cm->canInterpolate ? 1 : 0);
  writeColor(w, cm->missingColor);
  writeColor(w, cm->unavailableColor);
  w.writeU32(static_cast<uint32_t>(cm->bins.size()));
  for (const auto& b : cm->bins) {
    w.writeString(b.label);
    w.writeU8(b.isLinear ? 1 : 0);
    w.writeF64(b.l);
    w.writeF64(b.u);
    w.writeU8(b.r);
    w.writeU8(b.g);
    w.writeU8(b.b);
    w.writeU8(b.a);
    w.writeU8(b.r2);
    w.writeU8(b.g2);
    w.writeU8(b.b2);
    w.writeU8(b.a2);
    w.writeF64(b.d);
  }
}

bool readColorMap(BinReader& r, std::shared_ptr<RgColorMap>& outCm)
{
  uint8_t present = 0;
  if (!r.readU8(present)) return false;
  if (present == 0) {
    outCm.reset();
    return true;
  }
  auto cm = std::make_shared<RgColorMap>();
  uint8_t interp = 0;
  if (!r.readString(cm->name) || !r.readString(cm->unit) || !r.readU8(interp) ||
      !readColor(r, cm->missingColor) || !readColor(r, cm->unavailableColor)) {
    return false;
  }
  cm->canInterpolate = (interp != 0);

  uint32_t nBins = 0;
  if (!r.readU32(nBins) || nBins > 65536u) return false;
  cm->bins.resize(nBins);
  for (uint32_t i = 0; i < nBins; ++i) {
    auto& b = cm->bins[i];
    uint8_t lin = 0;
    if (!r.readString(b.label) || !r.readU8(lin) ||
        !r.readF64(b.l) || !r.readF64(b.u) ||
        !r.readU8(b.r) || !r.readU8(b.g) || !r.readU8(b.b) || !r.readU8(b.a) ||
        !r.readU8(b.r2) || !r.readU8(b.g2) || !r.readU8(b.b2) || !r.readU8(b.a2) ||
        !r.readF64(b.d)) {
      return false;
    }
    b.isLinear = (lin != 0);
  }
  cm->buildIndex();
  outCm = std::move(cm);
  return true;
}

void writeRadial(BinWriter& w, const RgRadialData& rad)
{
  w.writeF64(rad.radarLocation.latDeg);
  w.writeF64(rad.radarLocation.lonDeg);
  w.writeF64(rad.radarLocation.heightKm);
  w.writeF64(rad.elevationDeg);
  w.writeF64(rad.elevationCos);
  w.writeF64(rad.distToFirstGateM);
  w.writeF64(rad.gateWidthKm);
  w.writeU32(static_cast<uint32_t>(rad.numRadials));
  w.writeU32(static_cast<uint32_t>(rad.numGates));
  w.writeF32Vec(rad.azimuths);
  w.writeF32Vec(rad.azimuthSpacings);
  w.writeF32Vec(rad.beamWidths);
  w.writeF32Vec(rad.values);
}

bool readRadial(BinReader& r, std::shared_ptr<RgRadialData>& outRad)
{
  auto rad = std::make_shared<RgRadialData>();
  uint32_t nRads = 0, nGates = 0;
  if (!r.readF64(rad->radarLocation.latDeg) ||
      !r.readF64(rad->radarLocation.lonDeg) ||
      !r.readF64(rad->radarLocation.heightKm) ||
      !r.readF64(rad->elevationDeg) ||
      !r.readF64(rad->elevationCos) ||
      !r.readF64(rad->distToFirstGateM) ||
      !r.readF64(rad->gateWidthKm) ||
      !r.readU32(nRads) ||
      !r.readU32(nGates)) {
    return false;
  }
  if (nRads == 0 || nGates == 0 || nRads > 65536u || nGates > 65536u) return false;
  rad->numRadials = nRads;
  rad->numGates = nGates;
  if (!r.readF32Vec(rad->azimuths, 65536u) ||
      !r.readF32Vec(rad->azimuthSpacings, 65536u) ||
      !r.readF32Vec(rad->beamWidths, 65536u) ||
      !r.readF32Vec(rad->values)) {
    return false;
  }
  if (rad->values.size() != static_cast<size_t>(nRads) * static_cast<size_t>(nGates)) {
    return false;
  }
  rad->buildAzimuthLUT(4);
  outRad = std::move(rad);
  return true;
}

void writeGrid(BinWriter& w, const RgGridData& grid)
{
  w.writeF64(grid.origin.latDeg);
  w.writeF64(grid.origin.lonDeg);
  w.writeF64(grid.origin.heightKm);
  w.writeF64(grid.latSpacingDeg);
  w.writeF64(grid.lonSpacingDeg);
  w.writeU32(static_cast<uint32_t>(grid.numLats));
  w.writeU32(static_cast<uint32_t>(grid.numLons));
  w.writeF32Vec(grid.values);
}

bool readGrid(BinReader& r, std::shared_ptr<RgGridData>& outGrid)
{
  auto grid = std::make_shared<RgGridData>();
  uint32_t nLats = 0, nLons = 0;
  if (!r.readF64(grid->origin.latDeg) ||
      !r.readF64(grid->origin.lonDeg) ||
      !r.readF64(grid->origin.heightKm) ||
      !r.readF64(grid->latSpacingDeg) ||
      !r.readF64(grid->lonSpacingDeg) ||
      !r.readU32(nLats) ||
      !r.readU32(nLons)) {
    return false;
  }
  if (nLats == 0 || nLons == 0 || nLats > 65536u || nLons > 65536u) return false;
  grid->numLats = nLats;
  grid->numLons = nLons;
  if (!r.readF32Vec(grid->values)) return false;
  if (grid->values.size() != static_cast<size_t>(nLats) * static_cast<size_t>(nLons)) {
    return false;
  }
  outGrid = std::move(grid);
  return true;
}

void writeHeightGrid(BinWriter& w, const RgHeightGridData& hg)
{
  w.writeF64(hg.origin.latDeg);
  w.writeF64(hg.origin.lonDeg);
  w.writeF64(hg.origin.heightKm);
  w.writeF64(hg.latSpacingDeg);
  w.writeF64(hg.lonSpacingDeg);
  const uint32_t nLayers = static_cast<uint32_t>(hg.layers.size());
  w.writeU32(nLayers);
  w.writeU32(static_cast<uint32_t>(hg.numLats));
  w.writeU32(static_cast<uint32_t>(hg.numLons));
  w.writeF32Vec(hg.heightsKm);
  for (uint32_t z = 0; z < nLayers; ++z) {
    if (hg.layers[z]) {
      w.writeF32Vec(hg.layers[z]->values);
    } else {
      std::vector<float> empty;
      w.writeF32Vec(empty);
    }
  }
}

bool readHeightGrid(BinReader& r, std::shared_ptr<RgHeightGridData>& outHg)
{
  auto hg = std::make_shared<RgHeightGridData>();
  uint32_t nLayers = 0, nLats = 0, nLons = 0;
  if (!r.readF64(hg->origin.latDeg) ||
      !r.readF64(hg->origin.lonDeg) ||
      !r.readF64(hg->origin.heightKm) ||
      !r.readF64(hg->latSpacingDeg) ||
      !r.readF64(hg->lonSpacingDeg) ||
      !r.readU32(nLayers) ||
      !r.readU32(nLats) ||
      !r.readU32(nLons)) {
    return false;
  }
  if (nLayers == 0 || nLayers > 512u || nLats == 0 || nLons == 0 ||
      nLats > 65536u || nLons > 65536u) {
    return false;
  }
  hg->numLayers = nLayers;
  hg->numLats = nLats;
  hg->numLons = nLons;
  if (!r.readF32Vec(hg->heightsKm, 512u) || hg->heightsKm.size() != nLayers) {
    return false;
  }
  const size_t expectedCells = static_cast<size_t>(nLats) * static_cast<size_t>(nLons);
  hg->layers.reserve(nLayers);
  for (uint32_t z = 0; z < nLayers; ++z) {
    auto slice = std::make_shared<RgGridData>();
    slice->origin = RgLLH(hg->origin.latDeg, hg->origin.lonDeg, static_cast<double>(hg->heightsKm[z]));
    slice->latSpacingDeg = hg->latSpacingDeg;
    slice->lonSpacingDeg = hg->lonSpacingDeg;
    slice->numLats = nLats;
    slice->numLons = nLons;
    if (!r.readF32Vec(slice->values) || slice->values.size() != expectedCells) {
      return false;
    }
    hg->layers.push_back(std::move(slice));
  }
  outHg = std::move(hg);
  return true;
}

void writeTimeHeight(BinWriter& w, const RgTimeHeightData& th)
{
  w.writeF64(th.location.latDeg);
  w.writeF64(th.location.lonDeg);
  w.writeF64(th.location.heightKm);
  w.writeI64(th.baseTime.epochSec);
  w.writeU32(static_cast<uint32_t>(th.numTimes));
  w.writeU32(static_cast<uint32_t>(th.numHeights));
  w.writeF32Vec(th.timeOffsetsSec);
  w.writeF32Vec(th.heightsKm);
  w.writeF32Vec(th.values);
}

bool readTimeHeight(BinReader& r, std::shared_ptr<RgTimeHeightData>& outTh)
{
  auto th = std::make_shared<RgTimeHeightData>();
  uint32_t nTimes = 0, nHeights = 0;
  if (!r.readF64(th->location.latDeg) ||
      !r.readF64(th->location.lonDeg) ||
      !r.readF64(th->location.heightKm) ||
      !r.readI64(th->baseTime.epochSec) ||
      !r.readU32(nTimes) ||
      !r.readU32(nHeights)) {
    return false;
  }
  if (nTimes == 0 || nHeights == 0 || nTimes > 65536u || nHeights > 65536u) {
    return false;
  }
  th->numTimes = nTimes;
  th->numHeights = nHeights;
  if (!r.readF32Vec(th->timeOffsetsSec, 65536u) || th->timeOffsetsSec.size() != nTimes) {
    return false;
  }
  if (!r.readF32Vec(th->heightsKm, 65536u) || th->heightsKm.size() != nHeights) {
    return false;
  }
  if (!r.readF32Vec(th->values) ||
      th->values.size() != static_cast<size_t>(nTimes) * static_cast<size_t>(nHeights)) {
    return false;
  }
  outTh = std::move(th);
  return true;
}

void writeDataTable(BinWriter& w, const RgDataTableData& tab)
{
  w.writeF64(tab.origin.latDeg);
  w.writeF64(tab.origin.lonDeg);
  w.writeF64(tab.origin.heightKm);
  w.writeI64(tab.time.epochSec);
  w.writeU32(static_cast<uint32_t>(tab.numRows));
  w.writeU32(static_cast<uint32_t>(tab.columns.size()));
  for (const auto& col : tab.columns) {
    w.writeString(col.name);
    w.writeString(col.units);
    w.writeU8(static_cast<uint8_t>(col.type));
    if (col.type == RgTableColumn::Type::Integer) {
      w.writeU32(static_cast<uint32_t>(col.intVals.size()));
      for (int32_t v : col.intVals) w.writeI32(v);
    } else if (col.type == RgTableColumn::Type::Float) {
      w.writeF32Vec(col.floatVals);
    } else {
      w.writeU32(static_cast<uint32_t>(col.strVals.size()));
      for (const std::string& s : col.strVals) w.writeString(s);
    }
  }
}

bool readDataTable(BinReader& r, std::shared_ptr<RgDataTableData>& outTab)
{
  auto tab = std::make_shared<RgDataTableData>();
  uint32_t nRows = 0, nCols = 0;
  if (!r.readF64(tab->origin.latDeg) ||
      !r.readF64(tab->origin.lonDeg) ||
      !r.readF64(tab->origin.heightKm) ||
      !r.readI64(tab->time.epochSec) ||
      !r.readU32(nRows) ||
      !r.readU32(nCols)) {
    return false;
  }
  if (nCols == 0 || nCols > 512u || nRows > 1000000u) return false;
  tab->numRows = nRows;
  tab->columns.reserve(nCols);
  for (uint32_t c = 0; c < nCols; ++c) {
    RgTableColumn col;
    uint8_t typeTag = 0;
    if (!r.readString(col.name) || !r.readString(col.units) || !r.readU8(typeTag)) {
      return false;
    }
    if (typeTag > static_cast<uint8_t>(RgTableColumn::Type::String)) return false;
    col.type = static_cast<RgTableColumn::Type>(typeTag);
    if (col.type == RgTableColumn::Type::Integer) {
      uint32_t n = 0;
      if (!r.readU32(n) || n > 1000000u) return false;
      col.intVals.resize(n);
      for (uint32_t i = 0; i < n; ++i) {
        if (!r.readI32(col.intVals[i])) return false;
      }
    } else if (col.type == RgTableColumn::Type::Float) {
      if (!r.readF32Vec(col.floatVals, 1000000u)) return false;
    } else {
      uint32_t n = 0;
      if (!r.readU32(n) || n > 1000000u) return false;
      col.strVals.resize(n);
      for (uint32_t i = 0; i < n; ++i) {
        if (!r.readString(col.strVals[i])) return false;
      }
    }
    tab->columns.push_back(std::move(col));
  }
  tab->detectSemanticColumns();
  outTab = std::move(tab);
  return true;
}

bool unwrapPayload(const uint8_t* data, size_t size, std::vector<uint8_t>& tmp,
                   const uint8_t*& outPtr, size_t& outLen)
{
  if (!data || size == 0) return false;
  if (rgIsGzip(data, size)) {
    if (!rgGzipDecompress(data, size, tmp)) return false;
    outPtr = tmp.data();
    outLen = tmp.size();
    return true;
  }
  outPtr = data;
  outLen = size;
  return true;
}

void writeBE32(std::vector<uint8_t>& out, uint32_t v)
{
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
  out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void appendPngChunk(std::vector<uint8_t>& out, const char tag[4],
                    const uint8_t* data, size_t len)
{
  writeBE32(out, static_cast<uint32_t>(len));
  const size_t typePos = out.size();
  out.insert(out.end(), tag, tag + 4);
  if (len > 0 && data) {
    out.insert(out.end(), data, data + len);
  }
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, out.data() + typePos, static_cast<uInt>(4 + len));
  writeBE32(out, static_cast<uint32_t>(crc));
}

RgJsonValue colorToJson(const RgColor& c)
{
  return RgJsonValue::array({
    RgJsonValue::integer(c.r),
    RgJsonValue::integer(c.g),
    RgJsonValue::integer(c.b),
    RgJsonValue::integer(c.a)
  });
}

bool colorFromJson(const RgJsonValue& j, RgColor& out)
{
  if (!j.isArray() || j.asArray().size() < 3) return false;
  const auto& a = j.asArray();
  out.r = static_cast<uint8_t>(std::clamp(a[0].asInt(0), 0, 255));
  out.g = static_cast<uint8_t>(std::clamp(a[1].asInt(0), 0, 255));
  out.b = static_cast<uint8_t>(std::clamp(a[2].asInt(0), 0, 255));
  out.a = static_cast<uint8_t>((a.size() >= 4) ? std::clamp(a[3].asInt(255), 0, 255) : 255);
  return true;
}

} // namespace

bool rgIsGzip(const uint8_t* data, size_t size)
{
  return data && size >= 2 && data[0] == 0x1Fu && data[1] == 0x8Bu;
}

bool rgGzipCompress(const uint8_t* data, size_t size, std::vector<uint8_t>& outGz)
{
  outGz.clear();
  if (!data && size > 0) return false;

  z_stream zs{};
  if (deflateInit2(&zs, Z_BEST_SPEED, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
    return false;
  }

  zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
  zs.avail_in = static_cast<uInt>(size);

  const uLong bound = deflateBound(&zs, static_cast<uLong>(size));
  outGz.resize(bound);
  zs.next_out = reinterpret_cast<Bytef*>(outGz.data());
  zs.avail_out = static_cast<uInt>(outGz.size());

  const int rc = deflate(&zs, Z_FINISH);
  if (rc != Z_STREAM_END) {
    deflateEnd(&zs);
    outGz.clear();
    return false;
  }
  outGz.resize(zs.total_out);
  deflateEnd(&zs);
  return true;
}

bool rgGzipDecompress(const uint8_t* data, size_t size, std::vector<uint8_t>& outRaw,
                      size_t maxBytes)
{
  outRaw.clear();
  if (!data || size == 0) return false;

  z_stream zs{};
  if (inflateInit2(&zs, 15 + 32) != Z_OK) {
    return false;
  }

  zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
  zs.avail_in = static_cast<uInt>(size);

  std::vector<uint8_t> chunk(65536);
  int rc = Z_OK;
  do {
    zs.next_out = reinterpret_cast<Bytef*>(chunk.data());
    zs.avail_out = static_cast<uInt>(chunk.size());
    rc = inflate(&zs, Z_NO_FLUSH);
    if (rc != Z_OK && rc != Z_STREAM_END) {
      inflateEnd(&zs);
      outRaw.clear();
      return false;
    }
    const size_t have = chunk.size() - zs.avail_out;
    if (outRaw.size() + have > maxBytes) {
      inflateEnd(&zs);
      outRaw.clear();
      return false;
    }
    outRaw.insert(outRaw.end(), chunk.data(), chunk.data() + have);
  } while (rc != Z_STREAM_END);

  inflateEnd(&zs);
  return true;
}

bool rgEncodePngRGBA(int width, int height, const uint8_t* topDownRGBA,
                     std::vector<uint8_t>& outPng)
{
  outPng.clear();
  if (width <= 0 || height <= 0 || !topDownRGBA) return false;

  const size_t rowBytes = static_cast<size_t>(width) * 4;
  std::vector<uint8_t> raw((1 + rowBytes) * static_cast<size_t>(height));
  for (int y = 0; y < height; ++y) {
    uint8_t* dst = raw.data() + static_cast<size_t>(y) * (1 + rowBytes);
    dst[0] = 0; // filter type None
    std::memcpy(dst + 1, topDownRGBA + static_cast<size_t>(y) * rowBytes, rowBytes);
  }

  uLongf compSize = compressBound(static_cast<uLong>(raw.size()));
  std::vector<uint8_t> comp(compSize);
  if (compress2(comp.data(), &compSize, raw.data(), static_cast<uLong>(raw.size()), Z_BEST_SPEED) != Z_OK) {
    return false;
  }
  comp.resize(compSize);

  static constexpr uint8_t kPngSig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
  outPng.reserve(64 + comp.size());
  outPng.insert(outPng.end(), kPngSig, kPngSig + 8);

  std::vector<uint8_t> ihdr;
  ihdr.reserve(13);
  writeBE32(ihdr, static_cast<uint32_t>(width));
  writeBE32(ihdr, static_cast<uint32_t>(height));
  ihdr.push_back(8); // bit depth
  ihdr.push_back(6); // color type RGBA
  ihdr.push_back(0); // compression
  ihdr.push_back(0); // filter
  ihdr.push_back(0); // interlace
  appendPngChunk(outPng, "IHDR", ihdr.data(), ihdr.size());
  appendPngChunk(outPng, "IDAT", comp.data(), comp.size());
  appendPngChunk(outPng, "IEND", nullptr, 0);
  return true;
}

bool rgEncodeProductBinary(const RgProductData& data, std::vector<uint8_t>& outGz)
{
  BinWriter w;
  w.writeBytes("RGPD", 4);
  w.writeU32(kWireVersion);
  w.writeU8(static_cast<uint8_t>(data.kind));
  w.writeString(data.typeName);
  w.writeString(data.rawUnits);
  w.writeString(data.vcp);
  w.writeString(data.colorMapName);
  w.writeI64(data.expiryInterval.millis);
  writeUnitTransform(w, data.colorMapUnitConv);
  writeColorMap(w, data.colorMap);

  if (data.kind == RgProductData::Kind::Radial && data.radial) {
    w.writeU8(1);
    writeRadial(w, *data.radial);
  } else if (data.kind == RgProductData::Kind::LatLonGrid && data.grid) {
    w.writeU8(2);
    writeGrid(w, *data.grid);
  } else if (data.kind == RgProductData::Kind::LatLonHeightGrid && data.heightGrid) {
    w.writeU8(3);
    writeHeightGrid(w, *data.heightGrid);
  } else if (data.kind == RgProductData::Kind::TimeHeightGrid && data.timeHeight) {
    w.writeU8(4);
    writeTimeHeight(w, *data.timeHeight);
  } else if (data.kind == RgProductData::Kind::DataTable && data.dataTable) {
    w.writeU8(5);
    writeDataTable(w, *data.dataTable);
  } else {
    w.writeU8(0);
  }

  return rgGzipCompress(w.buf.data(), w.buf.size(), outGz);
}

bool rgDecodeProductBinary(const uint8_t* data, size_t size, RgProductData& outData)
{
  outData = RgProductData{};
  std::vector<uint8_t> raw;
  const uint8_t* ptr = nullptr;
  size_t len = 0;
  if (!unwrapPayload(data, size, raw, ptr, len)) return false;

  BinReader r(ptr, len);
  char magic[4] = {};
  uint32_t ver = 0;
  uint8_t kind = 0;
  if (!r.readBytes(magic, 4) || std::memcmp(magic, "RGPD", 4) != 0 ||
      !r.readU32(ver) || ver != kWireVersion ||
      !r.readU8(kind)) {
    return false;
  }
  if (kind > static_cast<uint8_t>(RgProductData::Kind::DataTable)) return false;
  outData.kind = static_cast<RgProductData::Kind>(kind);

  if (!r.readString(outData.typeName) ||
      !r.readString(outData.rawUnits) ||
      !r.readString(outData.vcp) ||
      !r.readString(outData.colorMapName) ||
      !r.readI64(outData.expiryInterval.millis) ||
      !readUnitTransform(r, outData.colorMapUnitConv) ||
      !readColorMap(r, outData.colorMap)) {
    return false;
  }

  uint8_t payloadTag = 0;
  if (!r.readU8(payloadTag)) return false;
  if (payloadTag == 1) {
    if (!readRadial(r, outData.radial)) return false;
    outData.kind = RgProductData::Kind::Radial;
  } else if (payloadTag == 2) {
    if (!readGrid(r, outData.grid)) return false;
    outData.kind = RgProductData::Kind::LatLonGrid;
  } else if (payloadTag == 3) {
    if (!readHeightGrid(r, outData.heightGrid)) return false;
    outData.kind = RgProductData::Kind::LatLonHeightGrid;
  } else if (payloadTag == 4) {
    if (!readTimeHeight(r, outData.timeHeight)) return false;
    outData.kind = RgProductData::Kind::TimeHeightGrid;
  } else if (payloadTag == 5) {
    if (!readDataTable(r, outData.dataTable)) return false;
    outData.kind = RgProductData::Kind::DataTable;
  } else if (payloadTag != 0) {
    return false;
  }

  return r.atEnd() && outData.isValid();
}

bool rgEncodeVolumeBinary(bool unchanged, const RgVolumeLoadResult& vol, std::vector<uint8_t>& outGz)
{
  BinWriter w;
  w.writeBytes("RGVL", 4);
  w.writeU32(kWireVersion);
  w.writeU8(unchanged ? 1 : 0);
  if (unchanged) {
    return rgGzipCompress(w.buf.data(), w.buf.size(), outGz);
  }

  w.writeString(vol.volumeKey);
  w.writeString(vol.colorMapName);
  w.writeString(vol.rawUnit);
  w.writeString(vol.units);
  w.writeF64(vol.radarLat);
  w.writeF64(vol.radarLon);
  w.writeF64(vol.radarHeightKm);
  w.writeU8(vol.hasRadarLoc ? 1 : 0);
  writeUnitTransform(w, vol.colorMapUnitConv);
  writeColorMap(w, vol.colorMap);

  w.writeU32(static_cast<uint32_t>(vol.debugRecordLines.size()));
  for (const auto& line : vol.debugRecordLines) {
    w.writeString(line);
  }

  w.writeU32(static_cast<uint32_t>(vol.radialSlices.size()));
  for (const auto& rs : vol.radialSlices) {
    writeRadial(w, *rs);
  }

  w.writeU32(static_cast<uint32_t>(vol.gridSlices.size()));
  for (const auto& gs : vol.gridSlices) {
    writeGrid(w, *gs);
  }

  return rgGzipCompress(w.buf.data(), w.buf.size(), outGz);
}

bool rgDecodeVolumeBinary(const uint8_t* data, size_t size, bool& outUnchanged, RgVolumeLoadResult& outVol)
{
  outUnchanged = false;
  outVol = RgVolumeLoadResult{};

  std::vector<uint8_t> raw;
  const uint8_t* ptr = nullptr;
  size_t len = 0;
  if (!unwrapPayload(data, size, raw, ptr, len)) return false;

  BinReader r(ptr, len);
  char magic[4] = {};
  uint32_t ver = 0;
  uint8_t unch = 0;
  if (!r.readBytes(magic, 4) || std::memcmp(magic, "RGVL", 4) != 0 ||
      !r.readU32(ver) || ver != kWireVersion ||
      !r.readU8(unch)) {
    return false;
  }
  outUnchanged = (unch != 0);
  if (outUnchanged) {
    return r.atEnd();
  }

  uint8_t hasLoc = 0;
  if (!r.readString(outVol.volumeKey) ||
      !r.readString(outVol.colorMapName) ||
      !r.readString(outVol.rawUnit) ||
      !r.readString(outVol.units) ||
      !r.readF64(outVol.radarLat) ||
      !r.readF64(outVol.radarLon) ||
      !r.readF64(outVol.radarHeightKm) ||
      !r.readU8(hasLoc) ||
      !readUnitTransform(r, outVol.colorMapUnitConv) ||
      !readColorMap(r, outVol.colorMap)) {
    return false;
  }
  outVol.hasRadarLoc = (hasLoc != 0);

  uint32_t nLines = 0;
  if (!r.readU32(nLines) || nLines > 4096u) return false;
  outVol.debugRecordLines.resize(nLines);
  for (uint32_t i = 0; i < nLines; ++i) {
    if (!r.readString(outVol.debugRecordLines[i])) return false;
  }

  uint32_t nRads = 0;
  if (!r.readU32(nRads) || nRads > 256u) return false;
  outVol.radialSlices.reserve(nRads);
  for (uint32_t i = 0; i < nRads; ++i) {
    std::shared_ptr<RgRadialData> rs;
    if (!readRadial(r, rs)) return false;
    outVol.radialSlices.push_back(std::move(rs));
  }

  uint32_t nGrids = 0;
  if (!r.readU32(nGrids) || nGrids > 256u) return false;
  outVol.gridSlices.reserve(nGrids);
  for (uint32_t i = 0; i < nGrids; ++i) {
    std::shared_ptr<RgGridData> gs;
    if (!readGrid(r, gs)) return false;
    outVol.gridSlices.push_back(std::move(gs));
  }

  return r.atEnd() && (!outVol.radialSlices.empty() || !outVol.gridSlices.empty());
}

bool rgEncodePolylinesBinary(const RgPolylineSet& polylines, std::vector<uint8_t>& outGz)
{
  BinWriter w;
  w.writeBytes("RGPL", 4);
  w.writeU32(2u);
  w.writeU8(static_cast<uint8_t>(polylines.shapeType));
  w.writeU32(static_cast<uint32_t>(polylines.segments.size()));
  for (const auto& s : polylines.segments) {
    w.writeF32(s.latA);
    w.writeF32(s.lonA);
    w.writeF32(s.latB);
    w.writeF32(s.lonB);
  }
  w.writeU32(static_cast<uint32_t>(polylines.points.size()));
  for (const auto& p : polylines.points) {
    w.writeF32(p.lat);
    w.writeF32(p.lon);
  }
  w.writeU32(static_cast<uint32_t>(polylines.dbfFields.size()));
  for (const auto& f : polylines.dbfFields) {
    w.writeString(f);
  }
  return rgGzipCompress(w.buf.data(), w.buf.size(), outGz);
}

bool rgDecodePolylinesBinary(const uint8_t* data, size_t size, RgPolylineSet& outPolylines)
{
  outPolylines = RgPolylineSet{};
  std::vector<uint8_t> raw;
  const uint8_t* ptr = nullptr;
  size_t len = 0;
  if (!unwrapPayload(data, size, raw, ptr, len)) return false;

  BinReader r(ptr, len);
  char magic[4] = {};
  uint32_t ver = 0;
  if (!r.readBytes(magic, 4) || std::memcmp(magic, "RGPL", 4) != 0 ||
      !r.readU32(ver) || (ver != 1u && ver != 2u)) {
    return false;
  }

  if (ver == 2u) {
    uint8_t st = 0;
    if (!r.readU8(st)) return false;
    if (st == static_cast<uint8_t>(RgMapShapeType::Point)) {
      outPolylines.shapeType = RgMapShapeType::Point;
    } else if (st == static_cast<uint8_t>(RgMapShapeType::PolyLine)) {
      outPolylines.shapeType = RgMapShapeType::PolyLine;
    } else if (st == static_cast<uint8_t>(RgMapShapeType::Polygon)) {
      outPolylines.shapeType = RgMapShapeType::Polygon;
    } else {
      outPolylines.shapeType = RgMapShapeType::Unknown;
    }
  } else {
    outPolylines.shapeType = RgMapShapeType::PolyLine;
  }

  uint32_t nSegs = 0;
  if (!r.readU32(nSegs) || nSegs > 10000000u ||
      !r.has(static_cast<size_t>(nSegs) * 16)) {
    return false;
  }
  outPolylines.segments.resize(nSegs);
  for (uint32_t i = 0; i < nSegs; ++i) {
    auto& s = outPolylines.segments[i];
    if (!r.readF32(s.latA) || !r.readF32(s.lonA) ||
        !r.readF32(s.latB) || !r.readF32(s.lonB)) {
      return false;
    }
  }

  if (ver == 2u) {
    uint32_t nPts = 0;
    if (!r.readU32(nPts) || nPts > 2000000u ||
        !r.has(static_cast<size_t>(nPts) * 8)) {
      return false;
    }
    outPolylines.points.resize(nPts);
    for (uint32_t i = 0; i < nPts; ++i) {
      if (!r.readF32(outPolylines.points[i].lat) || !r.readF32(outPolylines.points[i].lon)) {
        return false;
      }
    }

    uint32_t nFields = 0;
    if (!r.readU32(nFields) || nFields > 1024u) {
      return false;
    }
    outPolylines.dbfFields.resize(nFields);
    for (uint32_t i = 0; i < nFields; ++i) {
      if (!r.readString(outPolylines.dbfFields[i])) {
        return false;
      }
    }
  }

  return r.atEnd();
}

bool rgEncodeMapLabelsBinary(const RgMapLabelSet& labels, std::vector<uint8_t>& outGz)
{
  BinWriter w;
  w.writeBytes("RGLB", 4);
  w.writeU32(1u);
  w.writeString(labels.fieldName);
  w.writeU32(static_cast<uint32_t>(labels.labels.size()));
  for (const auto& lbl : labels.labels) {
    w.writeF32(lbl.lat);
    w.writeF32(lbl.lon);
    w.writeString(lbl.text);
  }
  return rgGzipCompress(w.buf.data(), w.buf.size(), outGz);
}

bool rgDecodeMapLabelsBinary(const uint8_t* data, size_t size, RgMapLabelSet& outLabels)
{
  outLabels = RgMapLabelSet{};
  std::vector<uint8_t> raw;
  const uint8_t* ptr = nullptr;
  size_t len = 0;
  if (!unwrapPayload(data, size, raw, ptr, len)) return false;

  BinReader r(ptr, len);
  char magic[4] = {};
  uint32_t ver = 0;
  if (!r.readBytes(magic, 4) || std::memcmp(magic, "RGLB", 4) != 0 ||
      !r.readU32(ver) || ver != 1u ||
      !r.readString(outLabels.fieldName)) {
    return false;
  }

  uint32_t nLabels = 0;
  if (!r.readU32(nLabels) || nLabels > 500000u) {
    return false;
  }
  outLabels.labels.resize(nLabels);
  for (uint32_t i = 0; i < nLabels; ++i) {
    auto& lbl = outLabels.labels[i];
    if (!r.readF32(lbl.lat) || !r.readF32(lbl.lon) || !r.readString(lbl.text)) {
      return false;
    }
  }
  return r.atEnd();
}

bool rgEncodeEarthImageBinary(const RgEarthImage& img, std::vector<uint8_t>& outGz)
{
  if (!img.valid()) return false;
  BinWriter w;
  w.writeBytes("RGIM", 4);
  w.writeU32(kWireVersion);
  w.writeI32(img.width);
  w.writeI32(img.height);
  w.writeBytes(img.rgba.data(), img.rgba.size());
  return rgGzipCompress(w.buf.data(), w.buf.size(), outGz);
}

bool rgDecodeEarthImageBinary(const uint8_t* data, size_t size, RgEarthImage& outImg)
{
  outImg = RgEarthImage{};
  std::vector<uint8_t> raw;
  const uint8_t* ptr = nullptr;
  size_t len = 0;
  if (!unwrapPayload(data, size, raw, ptr, len)) return false;

  BinReader r(ptr, len);
  char magic[4] = {};
  uint32_t ver = 0;
  int32_t w = 0, h = 0;
  if (!r.readBytes(magic, 4) || std::memcmp(magic, "RGIM", 4) != 0 ||
      !r.readU32(ver) || ver != kWireVersion ||
      !r.readI32(w) || !r.readI32(h) ||
      w <= 0 || h <= 0 || w > 16384 || h > 16384) {
    return false;
  }
  const size_t nBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
  if (!r.has(nBytes)) return false;
  outImg.width = w;
  outImg.height = h;
  outImg.rgba.resize(nBytes);
  if (!r.readBytes(outImg.rgba.data(), nBytes)) return false;
  return r.atEnd() && outImg.valid();
}

RgJsonValue rgColorMapToJson(const RgColorMap& cm)
{
  RgJsonValue root = RgJsonValue::object();
  root.set("name", RgJsonValue::string(cm.name));
  root.set("unit", RgJsonValue::string(cm.unit));
  root.set("canInterpolate", RgJsonValue::boolean(cm.canInterpolate));
  root.set("missingColor", colorToJson(cm.missingColor));
  root.set("unavailableColor", colorToJson(cm.unavailableColor));

  RgJsonValue bins = RgJsonValue::array();
  for (const auto& b : cm.bins) {
    RgJsonValue jb = RgJsonValue::object();
    jb.set("label", RgJsonValue::string(b.label));
    jb.set("isLinear", RgJsonValue::boolean(b.isLinear));
    jb.set("l", RgJsonValue::number(b.l));
    jb.set("u", RgJsonValue::number(b.u));
    jb.set("c1", colorToJson(RgColor(b.r, b.g, b.b, b.a)));
    jb.set("c2", colorToJson(RgColor(b.r2, b.g2, b.b2, b.a2)));
    jb.set("d", RgJsonValue::number(b.d));
    bins.pushBack(std::move(jb));
  }
  root.set("bins", std::move(bins));
  return root;
}

bool rgColorMapFromJson(const RgJsonValue& j, RgColorMap& outCm)
{
  if (!j.isObject()) return false;
  outCm = RgColorMap{};
  outCm.name = j.get("name").asString("");
  outCm.unit = j.get("unit").asString("");
  outCm.canInterpolate = j.get("canInterpolate").asBool(true);
  colorFromJson(j.get("missingColor"), outCm.missingColor);
  colorFromJson(j.get("unavailableColor"), outCm.unavailableColor);

  const auto& binsVal = j.get("bins");
  if (binsVal.isArray()) {
    for (const auto& jb : binsVal.asArray()) {
      RgColorBin b;
      b.label = jb.get("label").asString("");
      b.isLinear = jb.get("isLinear").asBool(false);
      b.l = jb.get("l").asDouble(0.0);
      b.u = jb.get("u").asDouble(0.0);
      b.d = jb.get("d").asDouble(0.0);
      RgColor c1, c2;
      if (colorFromJson(jb.get("c1"), c1)) {
        b.r = c1.r; b.g = c1.g; b.b = c1.b; b.a = c1.a;
      }
      if (colorFromJson(jb.get("c2"), c2)) {
        b.r2 = c2.r; b.g2 = c2.g; b.b2 = c2.b; b.a2 = c2.a;
      }
      outCm.bins.push_back(std::move(b));
    }
  }
  outCm.buildIndex();
  return true;
}

std::string rgEncodeSourcesJson(const std::vector<RgSourceSnapshot>& sources,
                                const std::string& defaultEarthMapId)
{
  RgJsonValue root = RgJsonValue::object();
  root.set("defaultEarthMapId", RgJsonValue::string(defaultEarthMapId));

  RgJsonValue arr = RgJsonValue::array();
  for (const auto& src : sources) {
    RgJsonValue js = RgJsonValue::object();
    js.set("name", RgJsonValue::string(src.name));
    js.set("url", RgJsonValue::string("server://" + src.name));
    js.set("historyMinutes", RgJsonValue::integer(src.historyMinutes));
    js.set("connected", RgJsonValue::boolean(src.connected));
    js.set("statusText", RgJsonValue::string(src.statusText));
    js.set("revision", RgJsonValue::integer(static_cast<int64_t>(src.revision)));
    js.set("latestTime", RgJsonValue::integer(src.latestTime.getSecondsSinceEpoch()));
    js.set("totalRecords", RgJsonValue::integer(static_cast<int64_t>(src.totalRecords)));
    arr.pushBack(std::move(js));
  }
  root.set("sources", std::move(arr));
  return root.dump();
}

bool rgDecodeSourcesJson(std::string_view jsonText,
                         std::vector<RgWireSourceSummary>& outSources,
                         std::string& outDefaultEarthMapId)
{
  outSources.clear();
  outDefaultEarthMapId.clear();

  RgJsonValue root;
  if (!RgJsonValue::parse(jsonText, root) || !root.isObject()) return false;
  outDefaultEarthMapId = root.get("defaultEarthMapId").asString("");

  const auto& arr = root.get("sources");
  if (!arr.isArray()) return false;
  for (const auto& js : arr.asArray()) {
    if (!js.isObject()) continue;
    RgWireSourceSummary s;
    s.name = js.get("name").asString("");
    if (s.name.empty()) continue;
    s.url = js.get("url").asString("server://" + s.name);
    s.historyMinutes = js.get("historyMinutes").asInt(0);
    s.connected = js.get("connected").asBool(false);
    s.statusText = js.get("statusText").asString("");
    s.revision = static_cast<uint64_t>(std::max<int64_t>(0, js.get("revision").asInt64(0)));
    s.latestTime = RgTime(js.get("latestTime").asInt64(0));
    s.totalRecords = static_cast<size_t>(std::max<int64_t>(0, js.get("totalRecords").asInt64(0)));
    outSources.push_back(std::move(s));
  }
  return true;
}

std::string rgEncodeCatalogJson(const RgWireCatalogPayload& payload)
{
  RgJsonValue root = RgJsonValue::object();

  if (payload.hasSource) {
    RgJsonValue jsrc = RgJsonValue::object();
    const auto& src = payload.source;
    jsrc.set("name", RgJsonValue::string(src.name));
    jsrc.set("url", RgJsonValue::string("server://" + src.name));
    jsrc.set("historyMinutes", RgJsonValue::integer(src.historyMinutes));
    jsrc.set("connected", RgJsonValue::boolean(src.connected));
    jsrc.set("statusText", RgJsonValue::string(src.statusText));
    jsrc.set("revision", RgJsonValue::integer(static_cast<int64_t>(src.revision)));
    jsrc.set("latestTime", RgJsonValue::integer(src.latestTime.getSecondsSinceEpoch()));
    jsrc.set("totalRecords", RgJsonValue::integer(static_cast<int64_t>(src.totalRecords)));

    RgJsonValue jprods = RgJsonValue::object();
    for (const auto& pkv : src.products) {
      const auto& cat = pkv.second;
      RgJsonValue jp = RgJsonValue::object();
      jp.set("productName", RgJsonValue::string(cat.productName));
      jp.set("latestTime", RgJsonValue::integer(cat.latestTime.getSecondsSinceEpoch()));
      jp.set("latestSubtype", RgJsonValue::string(cat.latestSubtype));

      RgJsonValue jsubs = RgJsonValue::array();
      for (const auto& s : cat.subtypes) {
        jsubs.pushBack(RgJsonValue::string(s));
      }
      jp.set("subtypes", std::move(jsubs));

      RgJsonValue jbySub = RgJsonValue::object();
      for (const auto& skv : cat.bySubtype) {
        RgJsonValue jrecs = RgJsonValue::array();
        for (const auto& rec : skv.second) {
          RgJsonValue jr = RgJsonValue::array({
            RgJsonValue::integer(rec.time.getSecondsSinceEpoch()),
            RgJsonValue::string(rec.timeStr),
            RgJsonValue::boolean(rec.isData)
          });
          jrecs.pushBack(std::move(jr));
        }
        jbySub.set(skv.first, std::move(jrecs));
      }
      jp.set("bySubtype", std::move(jbySub));
      jprods.set(pkv.first, std::move(jp));
    }
    jsrc.set("products", std::move(jprods));
    root.set("source", std::move(jsrc));
  }

  if (payload.hasMetadata) {
    root.set("defaultEarthMapId", RgJsonValue::string(payload.defaultEarthMapId));

    RgJsonValue jtc = RgJsonValue::object();
    for (const auto& kv : payload.prodTextColors) {
      RgJsonValue jst = RgJsonValue::object();
      jst.set("abbrev", RgJsonValue::string(kv.second.abbrev));
      jst.set("color", colorToJson(kv.second.color));
      jst.set("hidden", RgJsonValue::boolean(kv.second.hidden));
      jtc.set(kv.first, std::move(jst));
    }
    root.set("prodTextColors", std::move(jtc));

    RgJsonValue jrules = RgJsonValue::array();
    for (const auto& rule : payload.productRules) {
      RgJsonValue jr = RgJsonValue::object();
      jr.set("pattern", RgJsonValue::string(rule.pattern));
      jr.set("className", RgJsonValue::string(rule.className));
      jr.set("wantsGeoX", RgJsonValue::boolean(rule.wantsGeoX));
      jrules.pushBack(std::move(jr));
    }
    root.set("productRules", std::move(jrules));

    RgJsonValue jmaps = RgJsonValue::array();
    for (const auto& m : payload.maps) {
      RgJsonValue jm = RgJsonValue::object();
      jm.set("type", RgJsonValue::string(m.type));
      jm.set("name", RgJsonValue::string(m.name));
      jm.set("location", RgJsonValue::string(m.location));
      jm.set("resolvedPath", RgJsonValue::string(m.resolvedPath));
      jm.set("color", RgJsonValue::array({
        RgJsonValue::integer(m.r),
        RgJsonValue::integer(m.g),
        RgJsonValue::integer(m.b)
      }));
      jmaps.pushBack(std::move(jm));
    }
    root.set("maps", std::move(jmaps));
  }

  return root.dump();
}

bool rgDecodeCatalogJson(std::string_view jsonText, RgWireCatalogPayload& outPayload)
{
  outPayload = RgWireCatalogPayload{};
  RgJsonValue root;
  if (!RgJsonValue::parse(jsonText, root) || !root.isObject()) return false;

  if (root.has("source") && root.get("source").isObject()) {
    outPayload.hasSource = true;
    const auto& jsrc = root.get("source");
    auto& src = outPayload.source;
    src.name = jsrc.get("name").asString("");
    src.url = jsrc.get("url").asString("server://" + src.name);
    src.historyMinutes = jsrc.get("historyMinutes").asInt(0);
    src.connected = jsrc.get("connected").asBool(false);
    src.statusText = jsrc.get("statusText").asString("");
    src.revision = static_cast<uint64_t>(std::max<int64_t>(0, jsrc.get("revision").asInt64(0)));
    src.latestTime = RgTime(jsrc.get("latestTime").asInt64(0));
    src.totalRecords = static_cast<size_t>(std::max<int64_t>(0, jsrc.get("totalRecords").asInt64(0)));

    const auto& jprods = jsrc.get("products");
    if (jprods.isObject()) {
      for (const auto& pkv : jprods.asObject()) {
        const auto& jp = pkv.second;
        if (!jp.isObject()) continue;
        ProductCatalog cat;
        cat.productName = jp.get("productName").asString(pkv.first);
        cat.latestTime = RgTime(jp.get("latestTime").asInt64(0));
        cat.latestSubtype = jp.get("latestSubtype").asString("");

        const auto& jsubs = jp.get("subtypes");
        if (jsubs.isArray()) {
          for (const auto& js : jsubs.asArray()) {
            cat.subtypes.push_back(js.asString(""));
          }
        }

        const auto& jbySub = jp.get("bySubtype");
        if (jbySub.isObject()) {
          for (const auto& skv : jbySub.asObject()) {
            if (!skv.second.isArray()) continue;
            auto& vec = cat.bySubtype[skv.first];
            vec.reserve(skv.second.asArray().size());
            for (const auto& jr : skv.second.asArray()) {
              if (!jr.isArray() || jr.asArray().size() < 3) continue;
              const auto& arr = jr.asArray();
              RecordEntry rec;
              rec.time = RgTime(arr[0].asInt64(0));
              rec.timeStr = arr[1].asString("");
              rec.product = cat.productName;
              rec.subtype = skv.first;
              rec.isData = arr[2].asBool(false);
              vec.push_back(std::move(rec));
            }
          }
        }
        src.products[pkv.first] = std::move(cat);
      }
    }
  }

  if (root.has("prodTextColors") || root.has("productRules") || root.has("maps") || root.has("defaultEarthMapId")) {
    outPayload.hasMetadata = true;
    outPayload.defaultEarthMapId = root.get("defaultEarthMapId").asString("");

    const auto& jtc = root.get("prodTextColors");
    if (jtc.isObject()) {
      for (const auto& kv : jtc.asObject()) {
        if (!kv.second.isObject()) continue;
        ProductTextStyle st;
        st.abbrev = kv.second.get("abbrev").asString(kv.first);
        colorFromJson(kv.second.get("color"), st.color);
        st.hidden = kv.second.get("hidden").asBool(false);
        outPayload.prodTextColors[kv.first] = std::move(st);
      }
    }

    const auto& jrules = root.get("productRules");
    if (jrules.isArray()) {
      for (const auto& jr : jrules.asArray()) {
        if (!jr.isObject()) continue;
        ProductGeoRule rule;
        rule.pattern = jr.get("pattern").asString("");
        rule.className = jr.get("className").asString("");
        rule.wantsGeoX = jr.get("wantsGeoX").asBool(true);
        if (!rule.pattern.empty()) {
          outPayload.productRules.push_back(std::move(rule));
        }
      }
    }

    const auto& jmaps = root.get("maps");
    if (jmaps.isArray()) {
      for (const auto& jm : jmaps.asArray()) {
        if (!jm.isObject()) continue;
        MapCatalogEntry m;
        m.type = jm.get("type").asString("");
        m.name = jm.get("name").asString("");
        m.location = jm.get("location").asString("");
        m.resolvedPath = jm.get("resolvedPath").asString("");
        const auto& jcol = jm.get("color");
        if (jcol.isArray() && jcol.asArray().size() >= 3) {
          m.r = static_cast<unsigned char>(std::clamp(jcol.asArray()[0].asInt(255), 0, 255));
          m.g = static_cast<unsigned char>(std::clamp(jcol.asArray()[1].asInt(255), 0, 255));
          m.b = static_cast<unsigned char>(std::clamp(jcol.asArray()[2].asInt(255), 0, 255));
        }
        if (!m.name.empty()) {
          outPayload.maps.push_back(std::move(m));
        }
      }
    }
  }

  return true;
}

} // namespace w2sdl
