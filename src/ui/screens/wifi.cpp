#include "ui/screens/home.h"

#include <algorithm>
#include <fstream>
#include <utility>

#include "ui/widgets/text.h"
#include "ui/widgets/chrome.h"
#include "ui/widgets/list.h"

namespace gb::ui::screens {
namespace {

std::string Fit(std::string text, const std::size_t max) {
  if (text.size() <= max) return text;
  if (max <= 3) return text.substr(0, max);
  return text.substr(0, max - 3) + "...";
}

void Signal(render::Surface240& surface, int x, int y, const int signal,
            const render::Theme& theme) {
  const int filled = std::clamp((signal + 24) / 25, 0, 4);
  for (int i = 0; i < 4; ++i) {
    const int h = 3 + i * 3;
    const auto color = i < filled ? theme.success : theme.panel_border;
    surface.FillRect(x + i * 5, y + 12 - h, 3, h, color);
  }
}

void Header(render::Surface240& surface, const render::Theme& theme,
            const std::string& title) {
  widgets::DrawMenuFrame(surface, theme, title);
}

void DrawKeyboard(render::Surface240& surface, const render::Theme& theme,
                  const std::string_view chars, const int selected) {
  constexpr int kColumns = 6;
  constexpr int kCellWidth = 31;
  constexpr int kCellHeight = 18;
  constexpr int kStartX = 25;
  constexpr int kStartY = 100;
  for (int i = 0; i < static_cast<int>(chars.size()); ++i) {
    const int x = kStartX + (i % kColumns) * kCellWidth;
    const int y = kStartY + (i / kColumns) * kCellHeight;
    const bool active = i == selected;
    if (active) widgets::DrawSelection(surface, theme, {x, y, 28, 15});
    else surface.FillRect(x, y, 28, 15, theme.bg);
    surface.StrokeRect(x, y, 28, 15, active ? theme.gold : theme.panel_border);
    std::string glyph(1, chars[static_cast<std::size_t>(i)]);
    if (glyph == " ") glyph = "_";
    widgets::DrawText(surface, x + 11, y + 4, glyph, theme.text, 1, true);
  }
}

void DrawCountryKeyboard(render::Surface240& surface, const render::Theme& theme,
                         const int selected) {
  constexpr std::string_view kChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  constexpr int kColumns = 7;
  constexpr int kCellWidth = 26;
  constexpr int kCellHeight = 20;
  constexpr int kStartX = 29;
  constexpr int kStartY = 106;
  for (int i = 0; i < static_cast<int>(kChars.size()); ++i) {
    const int x = kStartX + (i % kColumns) * kCellWidth;
    const int y = kStartY + (i / kColumns) * kCellHeight;
    const bool active = i == selected;
    if (active) widgets::DrawSelection(surface, theme, {x, y, 22, 16});
    else surface.FillRect(x, y, 22, 16, theme.bg);
    surface.StrokeRect(x, y, 22, 16, active ? theme.gold : theme.panel_border);
    widgets::DrawContentText(surface, x + 8, y + 4, std::string(1, kChars[i]),
                      theme.text, 1);
  }
}

}  // namespace

const std::vector<WifiCountry>& WifiCountries() {
  // Use the same offline list as gamebird-identity. The screen font is ASCII.
  static const auto countries = [] {
    std::vector<WifiCountry> rows;
    std::ifstream file("/usr/share/zoneinfo/iso3166.tab");
    for (std::string line; std::getline(file, line);) {
      if (line.size() < 4 || line[2] != '\t' || line[0] < 'A' || line[0] > 'Z' ||
          line[1] < 'A' || line[1] > 'Z') continue;
      WifiCountry row{line.substr(0, 2), line.substr(3)};
      if (row.code == "AX") row.name = "Aland Islands";
      if (row.code == "CI") row.name = "Cote d'Ivoire";
      if (row.code == "CW") row.name = "Curacao";
      if (row.code == "RE") row.name = "Reunion";
      if (row.code == "GB") row.name = "United Kingdom";
      if (row.code == "GS") row.name = "S. Georgia & S. Sandwich";
      if (row.code == "HM") row.name = "Heard & McDonald Islands";
      if (row.code == "IO") row.name = "British Indian Ocean Terr.";
      rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
      return a.name < b.name;
    });
    return rows;
  }();
  return countries;
}

int WifiCountryIndex(std::string_view code) {
  const auto& countries = WifiCountries();
  const auto match = std::find_if(countries.begin(), countries.end(),
                                  [code](const auto& row) { return row.code == code; });
  return match == countries.end() ? -1 : static_cast<int>(match - countries.begin());
}

void DrawWifi(render::Surface240& surface,
              const render::Theme& theme,
              const WifiView view,
              const std::string& connected_ssid,
              const std::string& ipv4,
              const bool connected,
              const int connected_signal,
              const bool wifi_enabled,
              const std::string& country,
              const std::vector<WifiNetworkItem>& networks,
              int selected,
              const std::string& password_or_country,
              const int keyboard_page,
              const std::string& status, bool setup) {
  if (view == WifiView::Overview || view == WifiView::Connected) {
    Header(surface, theme, "WI-FI");
    surface.FillRect(16, 42, 208, 62, theme.bg);
    surface.StrokeRect(16, 42, 208, 62, theme.panel_border);
    surface.FillRect(25, 56, 8, 8, connected ? theme.success : theme.accent);
    widgets::DrawContentText(surface, 42, 50, connected ? "CONNECTED" :
                      (wifi_enabled ? "NOT CONNECTED" : "WI-FI OFF"),
                      theme.text, 1);
    widgets::DrawContentText(surface, 42, 66,
                      connected ? Fit(connected_ssid, 21) : "Choose a network",
                      theme.text, 1);
    if (connected) Signal(surface, 195, 57, connected_signal, theme);
    if (connected && !ipv4.empty()) {
      widgets::DrawContentText(surface, 25, 82, ipv4, theme.text, 2);
    } else if (connected) {
      widgets::DrawContentText(surface, 25, 86, "No IPv4 address", theme.text_dim, 1);
    }

    if (view == WifiView::Connected) {
      widgets::DrawReadableText(surface, 26, 126, "Wi-Fi connected", theme.success);
      widgets::DrawContentText(surface, 26, 151, "Time zone is next", theme.text, 1);
      widgets::DrawMenuFooter(surface, theme, "B:BACK");
      return;
    }

    const std::vector<std::string> rows = {
        "Browse nearby networks",
        connected ? "Disconnect from Wi-Fi" : "Disconnect (not connected)",
        country.empty() ? "Set Wi-Fi country" : "Wi-Fi country: " + country,
    };
    widgets::DrawList(surface, 16, 110, 208, 84, 28, rows, selected, theme);
    if (!status.empty()) widgets::DrawContentText(surface, 16, 196, Fit(status, 34), theme.text_dim, 1);
    widgets::DrawMenuFooter(surface, theme, setup ? "A:SELECT X:REFRESH B:SETUP" : "A:SELECT X:REFRESH B:TOOLS");
    return;
  }

  if (view == WifiView::Networks) {
    Header(surface, theme, "NEARBY WI-FI");
    widgets::DrawMenuFooter(surface, theme, "A:CONNECT  X:RESCAN  B:BACK");
    if (networks.empty()) {
      widgets::DrawContentText(surface, 16, 90, "NO NETWORKS FOUND", theme.text_dim, 1);
    }
    const auto window = widgets::ScrollingList(theme, selected, networks.size(), 7, 22, 4);
    surface.ClipRows(44, 198);
    for (int row = 0; row < window.rows; ++row)
      surface.FillRect(16, 44 + row * 22 - window.shift, 208, 19, theme.panel);
    if (selected >= 0 && selected < static_cast<int>(networks.size()))
      widgets::DrawSelection(surface, theme, {16, 44 + window.highlight, 208, 19});
    for (int row = 0; row < window.rows; ++row) {
      const int i = window.first + row;
      const auto& network = networks[static_cast<std::size_t>(i)];
      const int y = 44 + row * 22 - window.shift;
      widgets::DrawContentText(surface, 22, y + 5, network.active ? "*" : " ",
                        theme.text, 1);
      widgets::DrawContentText(surface, 32, y + 5, Fit(network.ssid, 22),
                        theme.text, 1);
      if (network.secured) widgets::DrawContentText(surface, 172, y + 5, "LOCK", theme.text_dim, 1);
      Signal(surface, 199, y + 2, network.signal, theme);
    }
    surface.ClipRows();
    if (!status.empty()) widgets::DrawContentText(surface, 16, 198, Fit(status, 34), theme.text_dim, 1);
    return;
  }

  if (view == WifiView::Password) {
    Header(surface, theme, "CONNECT TO " + Fit(connected_ssid, 20));
    widgets::DrawContentText(surface, 16, 42, "PASSWORD", theme.text_dim, 1);
    surface.FillRect(16, 56, 208, 26, theme.bg);
    surface.StrokeRect(16, 56, 208, 26, theme.panel_border);
    const std::string_view password(password_or_country);
    if (password.empty()) {
      widgets::DrawContentText(surface, 23, 65, "(enter password)", theme.text_dim, 1);
    } else {
      constexpr std::size_t kColumns = 32;
      widgets::DrawText(surface, 23, 61, password.substr(0, kColumns), theme.text, 1, true);
      if (password.size() > kColumns) {
        widgets::DrawText(surface, 23, 72, password.substr(kColumns), theme.text, 1, true);
      }
    }
    widgets::DrawContentText(surface, 16, 88,
                      keyboard_page == 0 ? "lowercase" :
                      (keyboard_page == 1 ? "UPPERCASE" : "symbols"),
                      theme.text_dim, 1);
    DrawKeyboard(surface, theme, kWifiKeyboardPages[static_cast<std::size_t>(keyboard_page)],
                 selected);
    widgets::DrawMenuFooter(surface, theme, "A:TYPE Y:DEL X:JOIN B:BACK");
    widgets::DrawContentText(surface, 108, 88, "L/R:PAGE", theme.text_dim);
    return;
  }

  if (view == WifiView::Country) {
    Header(surface, theme, "WI-FI COUNTRY");
    static const auto labels = [] {
      std::vector<std::string> rows;
      for (const auto& country : WifiCountries()) rows.push_back(country.code + "  " + country.name);
      return rows;
    }();
    widgets::DrawContentText(surface, 16, 38, "Left / Right to page", theme.text_dim);
    const auto position = std::to_string(selected + 1) + "/" + std::to_string(labels.size());
    widgets::DrawText(surface, 224 - widgets::MeasureTextWidth(position), 38, position, theme.accent);
    widgets::DrawList(surface, 16, 52, 208, kWifiCountryRows * 22, 22, labels, selected, theme);
    widgets::DrawMenuFooter(surface, theme, "A:SET X:TYPE-CODE B:BACK");
    return;
  }

  Header(surface, theme, "COUNTRY CODE");
  widgets::DrawContentText(surface, 16, 42, "CURRENT: " + (country.empty() ? std::string("NOT SET") : country), theme.text_dim, 1);
  widgets::DrawContentText(surface, 16, 60, "NEW CODE: " + (password_or_country.empty() ? std::string("__") : password_or_country), theme.text, 1);
  const int index = WifiCountryIndex(password_or_country);
  widgets::DrawContentText(surface, 16, 80, index < 0 ? "Enter a two-letter code" :
                           WifiCountries()[index].name, theme.text_dim, 1);
  DrawCountryKeyboard(surface, theme, selected);
  if (!status.empty()) widgets::DrawContentText(surface, 16, 196, Fit(status, 34), theme.text_dim, 1);
  widgets::DrawMenuFooter(surface, theme, "A:TYPE Y:DEL X:SET B:BACK");
}

}  // namespace gb::ui::screens
