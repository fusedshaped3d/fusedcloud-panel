// Shared look, widgets and helpers for all panel pages.
#pragma once
#include <lvgl.h>

#include <functional>
#include <string>

#include "activity.h"
#include "printer_link.h"
#include "printers.h"
#include "printer_state.h"
#include "ams_info.h"
#include "profiles.h"

namespace ui {

enum class Page { Home, Farm, Prepare, Tools, Machine, Settings, Count };

// ---- theme (green = printing, blue = idle/action, amber = paused/warning, red = error)
struct ThemeDef { const char* name; uint32_t bg, card, card2, text, muted; };
struct AccentDef { const char* name; uint32_t color; };
constexpr int kThemeCount = 5, kAccentCount = 6;
extern const ThemeDef kThemes[kThemeCount];
extern const AccentDef kAccents[kAccentCount];
uint32_t themeVersion();                 // bumps on change; the UI rebuilds
void applyTheme(int theme, int accent);  // -1 keeps the current one
bool motionOn();
void pressFeedback(lv_obj_t* o);
lv_color_t cBg();
lv_color_t cCard();
lv_color_t cCard2();
lv_color_t cText();
lv_color_t cMuted();
lv_color_t cGreen();
lv_color_t cBlue();
lv_color_t cAmber();
lv_color_t cRed();

extern const Profile* prof;
const PrinterState& st();
bool online();

// ---- layout constants (800x480 screen)
constexpr int kStatusH = 48;
constexpr int kNavW = 104;
constexpr int kPad = 12;
constexpr int kContentW = 800 - kNavW - 2 * kPad;   // 672
constexpr int kContentH = 480 - kStatusH - 2 * kPad; // 408

// ---- widgets
lv_obj_t* box(lv_obj_t* parent, int w, int h);              // transparent container
lv_obj_t* card(lv_obj_t* parent, int w, int h);             // rounded panel
lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color);
// On-screen keyboard with the panel's key style (use instead of lv_keyboard_create)
lv_obj_t* keyboard(lv_obj_t* parent);
void styleKeys(lv_obj_t* buttonMatrix, const lv_font_t* font);
lv_obj_t* button(lv_obj_t* parent, const char* text, lv_color_t bg, int w, int h,
                 const lv_font_t* font = &lv_font_montserrat_16);
lv_obj_t* segmented(lv_obj_t* parent, const char** map, int w, int h = 48);
lv_obj_t* slotChip(lv_obj_t* parent, const AmsTray& t, int w, int h, bool active, bool selected);
// realistic AMS view (ui_ams_view.cpp)
lv_obj_t* spoolTile(lv_obj_t* parent, const AmsTray& t, int w, int h, bool active, bool selected,
                    const std::string& tag, bool spinning);
lv_obj_t* toolheadTile(lv_obj_t* parent, const PrinterState& s, int w, int h);
void amsBodyStyle(lv_obj_t* box, AmsKind k);
std::string trayLabel(const PrinterState& s, int trayIdx, const AmsTray** out);
// Klipper screen (ui_klipper.cpp): full UI for Klipper / Fused OS printers
void kmodeShow(int printerIndex, int page);   // 0 home .. 8 system
void kmodeGoTo(int page);
void kmodeClose();
bool kmodeOpen();
void kmodeSwitcher();                         // printer picker (Bambu + Klipper)
void kmodeFollowActive();                     // opens / closes with the active printer
void goToPanel(Page p);                       // leave the Klipper screen for a panel page
void klipperCenter(int printerIndex, int tab);
bool klipperCenterOpen();
std::string klipperAlertText(const PrinterState& s, bool& severe);   // "" = nothing to show
// launcher (ui_launcher.cpp): the one home screen - brands -> printers -> open
void launcherShow(int brand);       // -1 brand cards, 0 Bambu printers, 1 Klipper printers
void launcherWifiFirst();           // first start: Wi-Fi before anything else
void launcherClose();
bool launcherOpen();
void launcherOpenPrinter(int index);
void launcherRefresh();
void fusedPairDialog();   // Fused OS: pair by access code (no IP)
// screen sleep and start-up animation (ui_sleep.cpp)
void uiSleepTick();
void uiSleepNow();
void uiWake();
bool uiAsleep();
void uiNoteAttention();       // an alert happened: wake, stay awake for a minute
void uiSplashBegin();
void uiSplashReady();
void uiSplashTick();
bool uiSplashShowing();
void requestPortal();
// camera screen (ui_camera.cpp)
void cameraOpen(int printerIndex);
bool cameraIsOpen();
// drying flows (ui_drying.cpp)
void dryingFlowAms(int printerIndex, int unitId, int tempC, int hours, const std::string& material, bool rotate);
void dryingFlowBed(int printerIndex, int tempC, int hours, const std::string& material);
// load / unload scene (ui_filament_scene.cpp)
lv_obj_t* filamentScene(lv_obj_t* parent, int w, int h, const std::string& hubName);
void filamentSceneSet(lv_obj_t* scene, const PrinterState& s, int route, FilStep step, bool unloading, float k, int fromRoute);
void setEnabled(lv_obj_t* obj, bool enabled);
void setVisible(lv_obj_t* obj, bool visible);

// ---- animated widgets (ui_widgets.cpp)
lv_color_t tempColor(float c);                       // blue cold -> amber warm -> red hot
lv_obj_t* fanSpinner(lv_obj_t* parent, int size);    // spinning fan; speed follows %
void fanSpinnerSet(lv_obj_t* fan, int pct);
lv_obj_t* heatGauge(lv_obj_t* parent, int size, bool showStatus = true);  // arc gauge with target tick
void heatGaugeSet(lv_obj_t* gauge, float cur, float target, int maxC);
lv_obj_t* tempChip(lv_obj_t* parent, const char* name, int w, int h);      // small box: name + value
void tempChipSet(lv_obj_t* chip, float cur, float target);                 // colour + pulse when heating
void pulse(lv_obj_t* obj, bool on, int periodMs = 900);                   // breathing opacity
bool isHeating(float cur, float target);
void fadeIn(lv_obj_t* obj, int ms = 180);
lv_obj_t* lightBulb(lv_obj_t* parent, int size);     // lamp with rays; glows + breathes when on
void lightBulbSet(lv_obj_t* bulb, int on);           // 1 on, 0 off, -1 unknown
lv_obj_t* spoolSpin(lv_obj_t* parent, int size);     // filament spool; spokes turn while feeding
void spoolSpinSet(lv_obj_t* spool, lv_color_t color, bool spinning);
// ---- numpad / hex pad / colour picker (ui_numpad.cpp)
void numpadDialog(const char* title, const char* unit, int current, int minV, int maxV, const std::vector<int>& presets,
                  std::function<void(int)> onDone);   // 0 is always allowed (= off)
void hexpadDialog(const std::string& currentHex, std::function<void(const std::string&)> onDone);
void colorPickerDialog(const std::string& currentHex, std::function<void(const std::string&)> onDone);
// Opens the numpad for a heater of the active printer and sends the result (0 nozzle, 1 bed, 2 chamber).
void editHeater(int which);
int tempStep();                  // °C per -/+ press (1, 5, 10 or 25)
// ---- fans & lights quick panel (ui_quick.cpp)
void quickSheet();
bool quickSheetOpen();

// ---- events with captures
void onEvent(lv_obj_t* obj, lv_event_code_t code, std::function<void(lv_event_t*)> fn);
inline void onClick(lv_obj_t* obj, std::function<void()> fn) {
  onEvent(obj, LV_EVENT_CLICKED, [fn](lv_event_t*) { fn(); });
}

// ---- feedback
void toast(const char* text, lv_color_t color);
void confirm(const char* title, const char* text, const char* okText, lv_color_t okColor,
             std::function<void()> onOk);
// Send to the printer with feedback. Returns false (and shows why) if offline.
bool send(const std::string& json, const char* okToast = nullptr);

void goTo(Page p);
// ---- printers (ui_printers.cpp)
void showPrinterSwitcher();
void printerSwitcherRefresh();
void printerEditor(int index);   // -1 = add a new printer
void openFiles();                // Prepare > Files
void openFilament();             // Prepare > Filament
void openFilePath(const std::string& path);   // Prepare > Files > that file
// ---- error / attention screen (ui_errors.cpp)
void errorDialog(int printerIndex);
void errorDialogRefresh();
bool errorDialogOpen();
bool printerNeedsAttention(const PrinterState& s);
// ---- filament load/unload animation (ui_filament_anim.cpp)
void filamentAnimOpen(int printerIndex, int target, int tempC);   // target 255 = unload
bool filamentAnimIsOpen();
// Filament path diagram (ui_filament_path.cpp): slots -> feed lines -> toolhead, active route coloured.
lv_obj_t* filamentPath(lv_obj_t* parent, int w, int h, bool compact);
void filamentPathSet(lv_obj_t* view, const PrinterState& s, int activeTray, int flow, int nozzles);
// ---- edit a slot's material / colour (ui_filament_edit.cpp); amsId 255 = external spool
void filamentEditDialog(int amsId, int slot, const std::string& title);
void amsUnitDialog(int unitId);
void skipObjectsDialog();
// Printer drawing for Home (ui_printer_art.cpp)
lv_obj_t* printerArt(lv_obj_t* parent, int w, int h, const char* model);
void printerArtSet(lv_obj_t* art, const PrinterState& s);
// Step-by-step view of what the printer is doing (homing, calibration...) (ui_action.cpp)
void actionMonitorOpenCurrent();
void actionMonitorHome();
void actionMonitorCalibration(bool lidar, bool vibration, bool bed, bool motor);
// Home all axes the right way for this model (heats first on X1/H2/X2) and show the steps.
void homeAll();         // skip parts of the running print (ui_skip.cpp)   // humidity, temperature, dryer (AMS 2 Pro / HT)
void machineShow(int section);   // open Machine on a given tab (3 History, 4 Logs, 7 Health)

// ---- activity, notifications, lock (ui_overlays.cpp)
Activity& act();
void activityBegin();            // load saved history/settings
void activityTick();             // run automations, raise pop-ups/beeps, save
void showNotifications();
void lockNow();
bool isLocked();
void lockRefresh();
// 4-digit PIN keypad dialog; calls onDone with the digits (or "" if cancelled)
void pinDialog(const char* title, std::function<void(const std::string&)> onDone);
std::string fmtWhen(const Event& e);
const char* eventSymbol(EventKind k);
lv_color_t severityColor(Severity s);

// ---- formatting
std::string fmtTemp(float v);
std::string fmtTempPair(float v, float target);
std::string fmtDuration(int minutes);
int defaultNozzleTemp(const std::string& filamentType);
lv_color_t trayColor(const AmsTray& t);

// ---- pages
void homeBuild(lv_obj_t* page);      void homeRefresh();
void farmBuild(lv_obj_t* page);      void farmRefresh();
void prepareBuild(lv_obj_t* page);   void prepareRefresh();
void toolsBuild(lv_obj_t* page);     void toolsRefresh();
void toolsWizardsBuild(lv_obj_t* sec); void toolsWizardsRefresh();
void toolsAutoBuild(lv_obj_t* sec);    void toolsAutoRefresh();
void toolsCalibrationBuild(lv_obj_t* sec); void toolsCalibrationRefresh();
void toolsDryerBuild(lv_obj_t* sec);       void toolsDryerRefresh();
void toolsSoakBuild(lv_obj_t* sec);        void toolsSoakRefresh();
void toolsWizardStart(int i);              // open a wizard directly (0 filament, 1 cold pull, 2 nozzle)
void toolsWizardCancel();
void toolsShowLauncher();
void machineBuild(lv_obj_t* page);   void machineRefresh();
void settingsBuild(lv_obj_t* page);  void settingsRefresh();

}  // namespace ui
