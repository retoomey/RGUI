#pragma once

#include "rgBackend.h"
#include "rgJson.h"
#include "rgTypes.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace w2sdl
{

struct RgWireCatalogPayload
{
  bool hasSource = false;
  RgSourceSnapshot source;
  bool hasMetadata = false;
  std::map<std::string, ProductTextStyle> prodTextColors;
  std::vector<ProductGeoRule> productRules;
  std::vector<MapCatalogEntry> maps;
  std::string defaultEarthMapId;
};

struct RgWireSourceSummary
{
  std::string name;
  std::string url;
  int historyMinutes = 0;
  bool connected = false;
  std::string statusText;
  uint64_t revision = 0;
  RgTime latestTime;
  size_t totalRecords = 0;
};

// Gzip compression / decompression (RFC 1952)
bool rgIsGzip(const uint8_t* data, size_t size);
bool rgGzipCompress(const uint8_t* data, size_t size, std::vector<uint8_t>& outGz);
bool rgGzipDecompress(const uint8_t* data, size_t size, std::vector<uint8_t>& outRaw,
                      size_t maxBytes = 256u * 1024u * 1024u);

// PNG encoding from top-down RGBA buffer (used by both rgui_server and rgWebPlatform)
bool rgEncodePngRGBA(int width, int height, const uint8_t* topDownRGBA,
                     std::vector<uint8_t>& outPng);

// Binary gzipped payload codecs
bool rgEncodeProductBinary(const RgProductData& data, std::vector<uint8_t>& outGz);
bool rgDecodeProductBinary(const uint8_t* data, size_t size, RgProductData& outData);

bool rgEncodeVolumeBinary(bool unchanged, const RgVolumeLoadResult& vol, std::vector<uint8_t>& outGz);
bool rgDecodeVolumeBinary(const uint8_t* data, size_t size, bool& outUnchanged, RgVolumeLoadResult& outVol);

bool rgEncodePolylinesBinary(const RgPolylineSet& polylines, std::vector<uint8_t>& outGz);
bool rgDecodePolylinesBinary(const uint8_t* data, size_t size, RgPolylineSet& outPolylines);

bool rgEncodeMapLabelsBinary(const RgMapLabelSet& labels, std::vector<uint8_t>& outGz);
bool rgDecodeMapLabelsBinary(const uint8_t* data, size_t size, RgMapLabelSet& outLabels);

bool rgEncodeEarthImageBinary(const RgEarthImage& img, std::vector<uint8_t>& outGz);
bool rgDecodeEarthImageBinary(const uint8_t* data, size_t size, RgEarthImage& outImg);

// JSON codecs
RgJsonValue rgColorMapToJson(const RgColorMap& cm);
bool rgColorMapFromJson(const RgJsonValue& j, RgColorMap& outCm);

std::string rgEncodeSourcesJson(const std::vector<RgSourceSnapshot>& sources,
                                const std::string& defaultEarthMapId);
bool rgDecodeSourcesJson(std::string_view jsonText,
                         std::vector<RgWireSourceSummary>& outSources,
                         std::string& outDefaultEarthMapId);

std::string rgEncodeCatalogJson(const RgWireCatalogPayload& payload);
bool rgDecodeCatalogJson(std::string_view jsonText, RgWireCatalogPayload& outPayload);

} // namespace w2sdl
