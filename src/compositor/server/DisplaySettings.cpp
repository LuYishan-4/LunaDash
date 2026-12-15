#include "compositor/server/DisplaySettings.hpp"

#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "core/log/Log.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace LunaDash {
namespace {

using kwx::wayland::Mode;

constexpr auto kConfirmTime = std::chrono::seconds(15);

std::string modeId(const Mode &mode) {
  return std::to_string(mode.width) + "x" + std::to_string(mode.height) + "@" +
         std::to_string(mode.refresh);
}

std::string modeLabel(const Mode &mode) {
  char refresh[32];
  std::snprintf(refresh, sizeof refresh, "%.2f", mode.refresh / 1000.0);
  return std::to_string(mode.width) + " × " + std::to_string(mode.height) +
         " · " + refresh + " Hz";
}

// How the output shows frames now: what games get (see Presentation.hpp).
Json presentationSnapshot(const DisplayServer::Output &output) {
  using kwx::wayland::ContentType;
  using kwx::wayland::PresentMode;
  const auto &config = output.config();
  const char *mode = config.presentMode == PresentMode::Tearing    ? "tearing"
                     : config.presentMode == PresentMode::Adaptive ? "adaptive"
                                                                   : "vsync";
  static constexpr const char *kContentTypes[] = {"none", "graphics", "photo",
                                                  "video", "game"};
  const auto &capabilities = output.output().capabilities();
  return {{"presentMode", mode},
          {"contentType", kContentTypes[static_cast<int>(config.contentType)]},
          {"directScanout", output.shown().scanningOut()},
          {"hdr", config.hdr.has_value()},
          {"supports",
           {{"tearing", capabilities.tearing},
            {"adaptiveSync", capabilities.adaptiveSync},
            {"hdr", capabilities.hdr && output.output().maxLuminance() > 0}}}};
}

} // namespace

DisplaySettings::DisplaySettings(DisplayServer &server) : server_(server) {
  reloadPreferences();
  outputRemoved_ =
      server.outputRemoved.connect([this](DisplayServer::Output &output) {
        if (&output == pending_)
          clearPending();
      });
}

void DisplaySettings::reloadPreferences() {
  virtualSizes_ = virtualOutputSizes(desktopPreferences());
}

bool DisplaySettings::offersSizes() const {
  return server_.nested() && !server_.fullscreen();
}

Json DisplaySettings::modes() const {
  Json result = Json::array();
  const DisplayServer::Output *primary = server_.primaryOutput();
  if (!primary)
    return result;
  if (offersSizes()) {
    const int refresh = primary->config().mode.refresh;
    for (const Size size : virtualSizes_) {
      const Mode mode{size.width(), size.height(), refresh, false};
      result.push_back({{"id", modeId(mode)}, {"label", modeLabel(mode)}});
    }
    return result;
  }
  for (const Mode &mode : primary->output().modes())
    result.push_back({{"id", modeId(mode)}, {"label", modeLabel(mode)}});
  return result;
}

bool DisplaySettings::configure(const Json &changes, std::string *error) {
  DisplayServer::Output *primary = server_.primaryOutput();
  if (!primary || pending_ || !changes.is_object() || changes.empty()) {
    *error =
        "Confirm or revert the pending display change before applying another.";
    return false;
  }
  for (auto it = changes.begin(); it != changes.end(); ++it) {
    if (it.key() != "mode" && it.key() != "scale") {
      *error = "Unknown display setting.";
      return false;
    }
  }
  auto next = primary->config();
  if (jsonContains(changes, "scale")) {
    const Json scale = jsonValue(changes, "scale");
    if (!scale.is_number() || !std::isfinite(scale.get<double>()) ||
        scale.get<double>() < 1.0 || scale.get<double>() > 3.0) {
      *error = "Display scale must be between 1 and 3.";
      return false;
    }
    next.scale = static_cast<float>(scale.get<double>());
  }
  if (jsonContains(changes, "mode")) {
    const std::string id = jsonString(changes, "mode");
    const Json offered = modes();
    const bool found = std::ranges::any_of(offered, [&](const Json &entry) {
      return jsonString(entry, "id") == id;
    });
    const auto at = id.find('@');
    const auto size = parseVirtualOutputSize(id.substr(0, at));
    if (!found || !size || at == std::string::npos) {
      *error = "Choose a mode advertised by the active display.";
      return false;
    }
    next.mode = {size->width(), size->height(), std::stoi(id.substr(at + 1)),
                 false};
    for (const Mode &mode : primary->output().modes())
      if (modeId(mode) == id)
        next.mode = mode;
  }
  const auto previous = primary->config();
  if (!primary->configure(next)) {
    *error = "The display rejected this resolution, refresh rate or scale.";
    return false;
  }
  revertTimer_ = server_.loop().timer([this] { revert(); });
  if (!revertTimer_) {
    error_ = primary->configure(previous)
                 ? "Could not schedule display confirmation timeout."
                 : "Could not schedule confirmation timeout or restore the "
                   "previous display mode.";
    *error = error_;
    return false;
  }
  revertTimer_->armAfter(kConfirmTime);
  pending_ = primary;
  previous_ = previous;
  deadline_ = std::chrono::steady_clock::now() + kConfirmTime;
  error_.clear();
  return true;
}

void DisplaySettings::confirm() {
  if (!pending_)
    return;
  const auto &config = pending_->config();
  std::string error;
  if (!saveDisplaySettings(pending_->output().name(),
                           {{"width", config.mode.width},
                            {"height", config.mode.height},
                            {"refresh", config.mode.refresh},
                            {"scale", config.scale}},
                           &error))
    logWarning("Could not save display settings: %s", error.c_str());
  clearPending();
}

void DisplaySettings::revert() {
  if (!pending_)
    return;
  if (!pending_->configure(previous_))
    error_ = "Could not restore the previous display mode.";
  clearPending();
}

void DisplaySettings::clearPending() {
  revertTimer_.reset();
  deadline_ = {};
  pending_ = nullptr;
}

bool DisplaySettings::resize(const std::string &preset, std::string *error) {
  const auto size = parseVirtualOutputSize(preset);
  DisplayServer::Output *primary = server_.primaryOutput();
  if (!offersSizes() || !size || !primary ||
      std::ranges::find(virtualSizes_, *size) == virtualSizes_.end()) {
    *error = "Choose a size from virtualOutputSizes in a windowed nested "
             "session.";
    return false;
  }
  auto next = primary->config();
  next.mode.width = size->width();
  next.mode.height = size->height();
  if (!primary->configure(next)) {
    *error = "The nested window could not take this size.";
    return false;
  }
  return true;
}

Json DisplaySettings::snapshot() const {
  const DisplayServer::Output *primary = server_.primaryOutput();
  const auto now = std::chrono::steady_clock::now();
  const int revertSeconds =
      pending_ && deadline_ > now
          ? static_cast<int>(
                std::chrono::ceil<std::chrono::seconds>(deadline_ - now)
                    .count())
          : 0;
  const Rect area = primary ? primary->area() : Rect();
  const Mode mode = primary ? primary->config().mode : Mode{};
  Json nightLight = Json::array();
  for (const auto &output : server_.outputs())
    nightLight.push_back({{"output", output->output().name()},
                          {"temperature", server_.nightTemperature()},
                          {"error", ""}});
  return {{"nightLight", nightLight},
          {"width", std::max(1, area.width())},
          {"height", std::max(1, area.height())},
          {"pixelWidth", mode.width},
          {"pixelHeight", mode.height},
          {"modes", modes()},
          {"mode", primary ? modeId(mode) : std::string()},
          {"pending", pending_ != nullptr},
          {"revertSeconds", revertSeconds},
          {"error", error_},
          {"scale", primary ? primary->config().scale : 1.0f},
          {"refreshRate", mode.refresh / 1000.0},
          {"output", primary ? primary->output().name() : std::string()},
          {"nested", server_.nested()},
          {"fullscreen", server_.fullscreen()},
          {"presentation", primary ? presentationSnapshot(*primary) : Json::object()}};
}

} // namespace LunaDash
