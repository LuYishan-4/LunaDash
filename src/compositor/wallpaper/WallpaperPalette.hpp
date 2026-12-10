#pragma once
#include <nlohmann/json.hpp>

#include <filesystem>

namespace kwx {
class EventLoop;
}

namespace LunaDash {
void refreshWallpaperPalette(kwx::EventLoop &eventLoop,
                             const std::filesystem::path &path, bool video);
void cancelWallpaperPalette();
std::filesystem::path wallpaperPoster(const std::filesystem::path &path);
std::filesystem::path
wallpaperPlaybackPath(const std::filesystem::path &path);
nlohmann::json wallpaperMediaStatus();
} // namespace LunaDash
