// Copyright 2026 PandaBrowser contributors. BSD-3-Clause; see LICENSE.
#ifndef THIRD_PARTY_BLINK_RENDERER_PLATFORM_GRAPHICS_PANDA_SURFACE_NOISE_H_
#define THIRD_PARTY_BLINK_RENDERER_PLATFORM_GRAPHICS_PANDA_SURFACE_NOISE_H_

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "base/command_line.h"
#include "base/strings/string_number_conversions.h"
#include "components/ungoogled/ungoogled_switches.h"
#include "third_party/blink/renderer/platform/graphics/unaccelerated_static_bitmap_image.h"
#include "third_party/skia/include/core/SkData.h"
#include "third_party/skia/include/core/SkImage.h"

namespace blink {
inline uint32_t PandaNoiseSeed(const char* flag) {
  const auto* command = base::CommandLine::ForCurrentProcess();
  uint32_t seed = 0;
  const std::string value = command->HasSwitch(flag)
      ? command->GetSwitchValueASCII(flag)
      : command->GetSwitchValueASCII(switches::kFingerprint);
  base::StringToUint(value, &seed);
  return seed;
}
inline bool PandaNoiseEnabled(const char* surface) {
  const auto* command = base::CommandLine::ForCurrentProcess();
  if (!command->HasSwitch(switches::kFingerprint)) return false;
  const auto disabled = "," + command->GetSwitchValueASCII(switches::kDisableSpoofing) + ",";
  return disabled.find(std::string(",") + surface + ",") == std::string::npos;
}
inline uint32_t PandaNoiseHash(uint32_t seed, uint32_t x, uint32_t y) {
  uint32_t hash = seed ^ (x * 73856093u) ^ (y * 19349663u);
  hash ^= hash >> 16; hash *= 0x7feb352du;
  hash ^= hash >> 15; hash *= 0x846ca68bu;
  return hash ^ (hash >> 16);
}
// Readback copies only; bounded one-bit RGB changes, stable/idempotent at each
// coordinate. Alpha and blank transparent canvases stay untouched.
inline void PandaNoisePixels(void* address, const SkImageInfo& info,
                             size_t row_bytes, int source_x, int source_y,
                             const char* surface, const char* seed_flag) {
  if (!address || !PandaNoiseEnabled(surface) || info.width() <= 0 || info.height() <= 0 ||
      (info.colorType() != kRGBA_8888_SkColorType && info.colorType() != kBGRA_8888_SkColorType)) return;
  const uint32_t seed = PandaNoiseSeed(seed_flag);
  for (int y = 0; y < info.height(); ++y) {
    auto* row = static_cast<uint8_t*>(address) + static_cast<size_t>(y) * row_bytes;
    for (int x = 0; x < info.width(); ++x) {
      auto* pixel = row + static_cast<size_t>(x) * 4;
      if (!pixel[3]) continue;
      const uint32_t hash = PandaNoiseHash(seed, source_x + x, source_y + y);
      if (hash % 97u != 0) continue;
      const auto channel = hash % 3u;
      pixel[channel] = (pixel[channel] & 254u) | ((hash >> 8) & 1u);
    }
  }
}
inline scoped_refptr<StaticBitmapImage> PandaNoiseBitmap(
    scoped_refptr<StaticBitmapImage> image, bool webgl) {
  const char* surface = webgl ? "webgl" : "canvas";
  if (!image || !PandaNoiseEnabled(surface)) return image;
  const auto info = SkImageInfo::Make(image->width(), image->height(),
                                    kRGBA_8888_SkColorType, kUnpremul_SkAlphaType);
  if (info.computeMinByteSize() > 256u * 1024u * 1024u) return image;
  std::vector<uint8_t> pixels(info.computeMinByteSize());
  if (!image->PaintImageForCurrentFrame().readPixels(info, pixels.data(), info.minRowBytes(), 0, 0)) return image;
  PandaNoisePixels(pixels.data(), info, info.minRowBytes(), 0, 0, surface,
                   webgl ? "panda-webgl-seed" : "panda-canvas-seed");
  auto data = SkData::MakeWithCopy(pixels.data(), pixels.size());
  auto result = SkImages::RasterFromData(info, data, info.minRowBytes());
  return result ? UnacceleratedStaticBitmapImage::Create(result, image->Orientation()) : image;
}
}  // namespace blink
#endif
