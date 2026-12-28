/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// The plugin's window on Windows, made of plain Win32 controls. VSTGUI is
// not used because it does not build with MinGW.

#include "VSTOrgueEditor.h"

#include <windows.h>

#include <cstring>
#include <string>

#include "pluginterfaces/gui/iplugview.h"

#include "VSTOrgueController.h"
#include "VSTOrgueSender.h"

using namespace Steinberg;
using S = VSTOrgueSettings;

static constexpr int BASE_DPI = 96;
// the layout in pixels at BASE_DPI
static constexpr int WIDTH = 250;
static constexpr int HEIGHT = 78;
static constexpr int MARGIN = 12;
static constexpr int ROW_HEIGHT = 22;
static constexpr int STATUS_Y = 10;
static constexpr int DOT_SIZE = 10;
static constexpr int DOT_GAP = 8;
static constexpr int CHANNEL_Y = 42;
static constexpr int LABEL_Y_OFFSET = 3;
static constexpr int LABEL_WIDTH = 92;
static constexpr int COMBO_WIDTH = 132;

static constexpr int COMBO_ID = 100;
static constexpr UINT_PTR STATUS_TIMER_ID = 1;
static constexpr UINT STATUS_POLL_MS = 500;
static const wchar_t *const WINDOW_CLASS = L"VSTOrgueEditor";

static const COLORREF COLOUR_CONNECTED = RGB(0x2E, 0xA0, 0x43);
static const COLORREF COLOUR_NOT_CONNECTED = RGB(0x9A, 0x9A, 0x9A);
static const COLORREF COLOUR_PROBLEM = RGB(0xD1, 0x34, 0x38);

/** The number of open windows, which keep the window class registered */
static unsigned n_windows = 0;

static HINSTANCE get_module_instance() {
  HMODULE module = nullptr;

  GetModuleHandleExW(
    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
      | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
    reinterpret_cast<LPCWSTR>(&get_module_instance),
    &module);
  return module;
}

static int get_system_dpi() {
  HDC screen = GetDC(nullptr);
  const int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSY) : BASE_DPI;

  if (screen)
    ReleaseDC(nullptr, screen);
  return dpi > 0 ? dpi : BASE_DPI;
}

static std::wstring to_wide(const char *text) {
  return std::wstring(text, text + strlen(text)); // the texts are ASCII
}

/**
 * The text of the "From host" item: with the channel of the host's last
 * note, so that the user sees which channel the host sends
 */
static std::wstring get_from_host_text(unsigned hostChannel) {
  return L"From host (now "
    + (hostChannel ? std::to_wstring(hostChannel) : std::wstring(L"\u2013"))
    + L")";
}

static COLORREF get_status_colour(VSTOrgueSender::Status status) {
  return status == VSTOrgueSender::Status::CONNECTED  ? COLOUR_CONNECTED
    : status == VSTOrgueSender::Status::NOT_CONNECTED ? COLOUR_NOT_CONNECTED
                                                      : COLOUR_PROBLEM;
}

/**
 * A child window of the host's window with the status, painted with a
 * coloured dot, and a drop-down list of the channels. A timer asks the
 * processor for the status, because hosts need not pass on the status
 * parameter that the processor writes.
 */
class VSTOrgueEditorWin : public VSTOrgueEditor {
private:
  VSTOrgueController &r_controller;
  const int m_dpi;
  HINSTANCE m_instance;
  HWND m_window = nullptr;
  HWND m_combo = nullptr;
  HFONT m_font = nullptr;
  /** Whether the controls were created and not yet destroyed */
  bool m_HasControls = false;
  VSTOrgueSender::Status m_status = VSTOrgueSender::Status::NOT_CONNECTED;
  /** The host channel shown in the "From host" item */
  unsigned m_ShownHostChannel = 0;

  int Scale(int pixels) const { return MulDiv(pixels, m_dpi, BASE_DPI); }

  void CreateControls();
  void FitComboList();
  void DestroyControls();
  void OnPaint();
  void OnChannelChosen();
  void OnComboNotification(WORD notification);

  static ViewRect makeRect(int dpi);
  static LRESULT CALLBACK
  windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

public:
  explicit VSTOrgueEditorWin(VSTOrgueController &controller);
  /** Closes the window if the host has not called removed() */
  ~VSTOrgueEditorWin() override;

  tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override;
  void attachedToParent() override;
  void removedFromParent() override;
  void Update() override;
};

VSTOrgueEditor *VSTOrgueEditor::create(VSTOrgueController &controller) {
  return new VSTOrgueEditorWin(controller);
}

ViewRect VSTOrgueEditorWin::makeRect(int dpi) {
  return ViewRect(
    0, 0, MulDiv(WIDTH, dpi, BASE_DPI), MulDiv(HEIGHT, dpi, BASE_DPI));
}

VSTOrgueEditorWin::VSTOrgueEditorWin(VSTOrgueController &controller)
  : VSTOrgueEditor(&controller),
    r_controller(controller),
    m_dpi(get_system_dpi()),
    m_instance(get_module_instance()) {
  setRect(makeRect(m_dpi));
}

VSTOrgueEditorWin::~VSTOrgueEditorWin() {
  if (m_HasControls)
    VSTOrgueEditorWin::removedFromParent();
}

tresult PLUGIN_API VSTOrgueEditorWin::isPlatformTypeSupported(FIDString type) {
  return FIDStringsEqual(type, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
}

void VSTOrgueEditorWin::attachedToParent() {
  if (m_HasControls) // attached again without removed()
    DestroyControls();
  CreateControls();
  VSTOrgueEditor::attachedToParent();
}

void VSTOrgueEditorWin::removedFromParent() {
  VSTOrgueEditor::removedFromParent();
  DestroyControls();
}

void VSTOrgueEditorWin::CreateControls() {
  NONCLIENTMETRICSW metrics = {};
  HWND label = nullptr;

  if (n_windows == 0) {
    WNDCLASSEXW windowClass = {};

    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = m_instance;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = WINDOW_CLASS;
    RegisterClassExW(&windowClass);
  }
  ++n_windows;
  m_HasControls = true;
  metrics.cbSize = sizeof(metrics);
  if (SystemParametersInfoW(
        SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
    m_font = CreateFontIndirectW(&metrics.lfMessageFont);
  m_window = CreateWindowExW(
    0,
    WINDOW_CLASS,
    L"",
    WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
    0,
    0,
    Scale(WIDTH),
    Scale(HEIGHT),
    static_cast<HWND>(systemWindow),
    nullptr,
    m_instance,
    this);
  label = CreateWindowExW(
    0,
    L"STATIC",
    L"MIDI channel",
    WS_CHILD | WS_VISIBLE,
    Scale(MARGIN),
    Scale(CHANNEL_Y + LABEL_Y_OFFSET),
    Scale(LABEL_WIDTH),
    Scale(ROW_HEIGHT),
    m_window,
    nullptr,
    m_instance,
    nullptr);
  m_combo = CreateWindowExW(
    0,
    L"COMBOBOX",
    L"",
    WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
    Scale(MARGIN + LABEL_WIDTH),
    Scale(CHANNEL_Y),
    Scale(COMBO_WIDTH),
    Scale(ROW_HEIGHT),
    m_window,
    reinterpret_cast<HMENU>(static_cast<INT_PTR>(COMBO_ID)),
    m_instance,
    nullptr);
  for (HWND control : {label, m_combo})
    if (control && m_font)
      SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), 0);
  m_ShownHostChannel = r_controller.GetHostChannel();
  for (unsigned channel = S::CHANNEL.m_min; channel <= S::CHANNEL.m_max;
       ++channel) {
    const std::wstring text = channel == S::CHANNEL_FROM_HOST
      ? get_from_host_text(m_ShownHostChannel)
      : std::to_wstring(channel);

    SendMessageW(
      m_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
  }
  FitComboList();
  SetTimer(m_window, STATUS_TIMER_ID, STATUS_POLL_MS, nullptr);
  Update();
  r_controller.RequestStatus();
}

/**
 * Makes the drop-down list tall enough for all the channels. A list that
 * scrolls could move under the mouse pointer when it is clicked.
 */
void VSTOrgueEditorWin::FitComboList() {
  const LRESULT fieldHeight = SendMessageW(m_combo, CB_GETITEMHEIGHT, -1, 0);
  const LRESULT itemHeight = SendMessageW(m_combo, CB_GETITEMHEIGHT, 0, 0);
  const LRESULT nItems = SendMessageW(m_combo, CB_GETCOUNT, 0, 0);

  if (fieldHeight > 0 && itemHeight > 0 && nItems > 0)
    // the height of a combo box window includes its list
    SetWindowPos(
      m_combo,
      nullptr,
      0,
      0,
      Scale(COMBO_WIDTH),
      int(fieldHeight + itemHeight * nItems) + 4 * GetSystemMetrics(SM_CYEDGE),
      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void VSTOrgueEditorWin::DestroyControls() {
  if (m_window) {
    KillTimer(m_window, STATUS_TIMER_ID);
    DestroyWindow(m_window); // destroys the controls too
  }
  if (m_font)
    DeleteObject(m_font);
  m_window = nullptr;
  m_combo = nullptr;
  m_font = nullptr;
  m_HasControls = false;
  if (n_windows > 0 && --n_windows == 0)
    UnregisterClassW(WINDOW_CLASS, m_instance);
}

void VSTOrgueEditorWin::Update() {
  m_status = r_controller.GetStatus();
  if (m_window) {
    const unsigned hostChannel = r_controller.GetHostChannel();
    const WPARAM channelI = r_controller.GetChannel() - S::CHANNEL.m_min;
    // an open list is left as it is: changing it would move the highlight
    // away from the mouse pointer, and the list catches up when it closes
    const bool isListOpen = SendMessageW(m_combo, CB_GETDROPPEDSTATE, 0, 0);

    // the window's text is the status, for screen readers and tests
    SetWindowTextW(
      m_window, to_wide(VSTOrgueSender::getStatusName(m_status)).c_str());
    if (!isListOpen && hostChannel != m_ShownHostChannel) {
      const std::wstring text = get_from_host_text(hostChannel);
      const WPARAM itemI = S::CHANNEL_FROM_HOST - S::CHANNEL.m_min;

      SendMessageW(m_combo, CB_DELETESTRING, itemI, 0);
      SendMessageW(
        m_combo,
        CB_INSERTSTRING,
        itemI,
        reinterpret_cast<LPARAM>(text.c_str()));
      m_ShownHostChannel = hostChannel;
    }
    if (
      !isListOpen
      && SendMessageW(m_combo, CB_GETCURSEL, 0, 0) != LRESULT(channelI))
      SendMessageW(m_combo, CB_SETCURSEL, channelI, 0);
    InvalidateRect(m_window, nullptr, TRUE);
  }
}

void VSTOrgueEditorWin::OnPaint() {
  PAINTSTRUCT paint;
  HDC dc = BeginPaint(m_window, &paint);
  HBRUSH dotBrush = CreateSolidBrush(get_status_colour(m_status));
  HGDIOBJ oldBrush = SelectObject(dc, dotBrush);
  HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
  HGDIOBJ oldFont = m_font ? SelectObject(dc, m_font) : nullptr;
  const int dotTop
    = Scale(STATUS_Y) + (Scale(ROW_HEIGHT) - Scale(DOT_SIZE)) / 2;
  const std::wstring text = to_wide(VSTOrgueSender::getStatusName(m_status));
  RECT textRect = {
    Scale(MARGIN + DOT_SIZE + DOT_GAP),
    Scale(STATUS_Y),
    Scale(WIDTH - MARGIN),
    Scale(STATUS_Y + ROW_HEIGHT)};

  Ellipse(
    dc,
    Scale(MARGIN),
    dotTop,
    Scale(MARGIN) + Scale(DOT_SIZE),
    dotTop + Scale(DOT_SIZE));
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
  DrawTextW(
    dc,
    text.c_str(),
    int(text.size()),
    &textRect,
    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  if (oldFont)
    SelectObject(dc, oldFont);
  SelectObject(dc, oldPen);
  SelectObject(dc, oldBrush);
  DeleteObject(dotBrush);
  EndPaint(m_window, &paint);
}

void VSTOrgueEditorWin::OnChannelChosen() {
  const LRESULT index = SendMessageW(m_combo, CB_GETCURSEL, 0, 0);
  const unsigned channel = S::CHANNEL.m_min + unsigned(index);

  if (index >= 0 && channel != r_controller.GetChannel())
    r_controller.SetChannelFromEditor(channel);
}

/**
 * A channel counts as chosen when the list closes with it (CBN_SELENDOK) or
 * when it is chosen in the closed box, e.g. with the arrow keys or the
 * mouse wheel. The highlight moving in an open list is not a choice.
 */
void VSTOrgueEditorWin::OnComboNotification(WORD notification) {
  const bool isListOpen = SendMessageW(m_combo, CB_GETDROPPEDSTATE, 0, 0);

  if (
    notification == CBN_SELENDOK
    || (notification == CBN_SELCHANGE && !isListOpen))
    OnChannelChosen();
}

LRESULT CALLBACK VSTOrgueEditorWin::windowProc(
  HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  auto *pEditor = reinterpret_cast<VSTOrgueEditorWin *>(
    GetWindowLongPtrW(window, GWLP_USERDATA));
  LRESULT result = 0;

  if (message == WM_NCCREATE) {
    const auto *pCreate = reinterpret_cast<const CREATESTRUCTW *>(lParam);

    SetWindowLongPtrW(
      window,
      GWLP_USERDATA,
      reinterpret_cast<LONG_PTR>(pCreate->lpCreateParams));
    result = DefWindowProcW(window, message, wParam, lParam);
  } else if (pEditor && message == WM_NCDESTROY) {
    // also when the host destroys its window before calling removed()
    SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    pEditor->m_window = nullptr;
    pEditor->m_combo = nullptr;
    result = DefWindowProcW(window, message, wParam, lParam);
  } else if (pEditor && message == WM_PAINT)
    pEditor->OnPaint();
  else if (pEditor && message == WM_TIMER && wParam == STATUS_TIMER_ID)
    pEditor->r_controller.RequestStatus();
  else if (pEditor && message == WM_COMMAND && LOWORD(wParam) == COMBO_ID)
    pEditor->OnComboNotification(HIWORD(wParam));
  else
    result = DefWindowProcW(window, message, wParam, lParam);
  return result;
}
