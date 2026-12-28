/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// Opens the plugin's window in a window of its own, as a host does, and
// uses it as a user would. Given a file name, it also saves a picture of
// the window there as a BMP file.

#include <windows.h>

#include <cstdio>
#include <string>

#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"

#include "VSTOrgueIDs.h"
#include "VSTOrgueTestPlugin.h"
#include "check.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using S = VSTOrgueSettings;
using Status = VSTOrgueSender::Status;

static constexpr int COMBO_ID = 100; // as in VSTOrgueEditorWin.cpp

/** The text of a combo box item */
static std::wstring get_item_text(HWND combo, int itemI) {
  wchar_t text[64] = {};

  if (SendMessageW(combo, CB_GETLBTEXTLEN, itemI, 0) < 64)
    SendMessageW(combo, CB_GETLBTEXT, itemI, reinterpret_cast<LPARAM>(text));
  return text;
}

/** Delivers a status message to the controller as the processor sends it */
static void send_status(
  VSTOrgueController &controller, Status status, unsigned hostChannel) {
  IPtr<IMessage> oMessage = owned(new HostMessage());

  oMessage->setMessageID(VSTOrgueIDs::MSG_STATUS);
  oMessage->getAttributes()->setInt(
    VSTOrgueIDs::STATUS_ATTRIBUTE, int64(status));
  oMessage->getAttributes()->setInt(
    VSTOrgueIDs::HOST_CHANNEL_ATTRIBUTE, hostChannel);
  controller.notify(oMessage);
}

static std::wstring get_text(HWND window) {
  wchar_t text[64] = {};

  GetWindowTextW(window, text, 64);
  return text;
}

/** Handles the window messages for a while, e.g. for the status timer. */
static void pump_messages(unsigned durationMs) {
  const DWORD start = GetTickCount();

  while (GetTickCount() - start < durationMs) {
    MSG message;

    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    Sleep(10);
  }
}

static void save_picture(HWND window, const char *fileName) {
  RECT rect;

  // from the screen, as PrintWindow leaves out child windows under Wine
  GetWindowRect(window, &rect);

  const int width = rect.right - rect.left;
  const int height = rect.bottom - rect.top;
  HDC screenDc = GetDC(nullptr);
  HDC memoryDc = CreateCompatibleDC(screenDc);
  HBITMAP bitmap = CreateCompatibleBitmap(screenDc, width, height);
  HGDIOBJ oldBitmap = SelectObject(memoryDc, bitmap);
  BITMAPINFOHEADER info = {};
  std::string pixels(size_t(width) * height * 4, '\0');
  BITMAPFILEHEADER header = {};
  FILE *pFile = fopen(fileName, "wb");

  BitBlt(memoryDc, 0, 0, width, height, screenDc, rect.left, rect.top, SRCCOPY);
  info.biSize = sizeof(info);
  info.biWidth = width;
  info.biHeight = height;
  info.biPlanes = 1;
  info.biBitCount = 32;
  info.biCompression = BI_RGB;
  GetDIBits(
    memoryDc,
    bitmap,
    0,
    height,
    pixels.data(),
    reinterpret_cast<BITMAPINFO *>(&info),
    DIB_RGB_COLORS);
  header.bfType = 0x4D42; // "BM"
  header.bfOffBits = sizeof(header) + sizeof(info);
  header.bfSize = header.bfOffBits + DWORD(pixels.size());
  if (pFile) {
    fwrite(&header, sizeof(header), 1, pFile);
    fwrite(&info, sizeof(info), 1, pFile);
    fwrite(pixels.data(), pixels.size(), 1, pFile);
    fclose(pFile);
  }
  SelectObject(memoryDc, oldBitmap);
  DeleteObject(bitmap);
  DeleteDC(memoryDc);
  ReleaseDC(nullptr, screenDc);
}

static void test_window(const char *pictureFile) {
  VSTOrgueTestPlugin plugin;
  VSTOrgueController &controller = *plugin.o_controller;
  IPtr<IPlugView> oView = owned(controller.createView(ViewType::kEditor));
  ViewRect size;
  HWND parent = nullptr;
  HWND editor = nullptr;
  HWND combo = nullptr;

  CHECK(oView);
  CHECK(oView->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue);
  CHECK(
    oView->isPlatformTypeSupported(kPlatformTypeX11EmbedWindowID)
    != kResultTrue);
  CHECK(oView->getSize(&size) == kResultOk);
  CHECK(size.getWidth() > 100 && size.getHeight() > 40);
  parent = CreateWindowExW(
    0,
    L"STATIC",
    L"Host",
    WS_OVERLAPPEDWINDOW | WS_VISIBLE,
    100,
    100,
    size.getWidth() + 40,
    size.getHeight() + 60,
    nullptr,
    nullptr,
    GetModuleHandleW(nullptr),
    nullptr);
  CHECK(oView->attached(parent, kPlatformTypeHWND) == kResultOk);
  editor = FindWindowExW(parent, nullptr, L"VSTOrgueEditor", nullptr);
  combo
    = editor ? FindWindowExW(editor, nullptr, L"COMBOBOX", nullptr) : nullptr;
  CHECK(editor);
  CHECK(combo);

  // the initial values
  CHECK_EQ(SendMessageW(combo, CB_GETCOUNT, 0, 0), 17);
  CHECK_EQ(SendMessageW(combo, CB_GETCURSEL, 0, 0), 0);
  CHECK(get_item_text(combo, 0) == L"From host (now \u2013)");
  CHECK(get_item_text(combo, 1) == L"1");
  CHECK(get_item_text(combo, 16) == L"16");
  CHECK(get_text(editor) == L"Not connected");

  // the processor reports the channel of the host's notes
  send_status(controller, Status::NOT_CONNECTED, 3);
  CHECK(get_item_text(combo, 0) == L"From host (now 3)");
  CHECK_EQ(SendMessageW(combo, CB_GETCOUNT, 0, 0), 17);
  CHECK_EQ(SendMessageW(combo, CB_GETCURSEL, 0, 0), 0);

  // a value set by the host, e.g. from a saved project
  controller.setParamNormalized(
    VSTOrgueIDs::PARAM_CHANNEL, S::toNormalized(S::CHANNEL, 5));
  CHECK_EQ(SendMessageW(combo, CB_GETCURSEL, 0, 0), 5);

  // the user chooses channel 7
  SendMessageW(combo, CB_SETCURSEL, 7, 0);
  SendMessageW(
    editor,
    WM_COMMAND,
    MAKEWPARAM(COMBO_ID, CBN_SELCHANGE),
    reinterpret_cast<LPARAM>(combo));
  CHECK_EQ(controller.GetChannel(), 7u);
  CHECK(
    !plugin.o_handler->m_edits.empty()
    && plugin.o_handler->m_edits.back().m_kind == 'e');

  // the user goes back to the host's channel
  SendMessageW(combo, CB_SETCURSEL, 0, 0);
  SendMessageW(
    editor,
    WM_COMMAND,
    MAKEWPARAM(COMBO_ID, CBN_SELCHANGE),
    reinterpret_cast<LPARAM>(combo));
  CHECK_EQ(controller.GetChannel(), S::CHANNEL_FROM_HOST);

  // an open list is not changed by the status and the host's channel
  SendMessageW(combo, CB_SHOWDROPDOWN, TRUE, 0);
  CHECK(SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0));

  // the open list shows all the channels without scrolling
  COMBOBOXINFO comboInfo = {};
  RECT listRect = {};

  comboInfo.cbSize = sizeof(comboInfo);
  CHECK(GetComboBoxInfo(combo, &comboInfo) && comboInfo.hwndList);
  GetClientRect(comboInfo.hwndList, &listRect);
  CHECK(
    listRect.bottom - listRect.top
    >= 17 * SendMessageW(combo, CB_GETITEMHEIGHT, 0, 0));

  SendMessageW(combo, CB_SETCURSEL, 9, 0); // the highlight under the mouse
  send_status(controller, Status::NOT_CONNECTED, 4);
  CHECK_EQ(SendMessageW(combo, CB_GETCURSEL, 0, 0), 9);
  CHECK(get_item_text(combo, 0) == L"From host (now 3)");

  // the highlight moving in the open list is not a choice
  SendMessageW(
    editor,
    WM_COMMAND,
    MAKEWPARAM(COMBO_ID, CBN_SELCHANGE),
    reinterpret_cast<LPARAM>(combo));
  CHECK_EQ(controller.GetChannel(), S::CHANNEL_FROM_HOST);

  // the list closes with channel 9
  SendMessageW(
    editor,
    WM_COMMAND,
    MAKEWPARAM(COMBO_ID, CBN_SELENDOK),
    reinterpret_cast<LPARAM>(combo));
  CHECK_EQ(controller.GetChannel(), 9u);
  SendMessageW(combo, CB_SHOWDROPDOWN, FALSE, 0);
  CHECK(!SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0));

  // the closed list catches up
  send_status(controller, Status::NOT_CONNECTED, 4);
  CHECK(get_item_text(combo, 0) == L"From host (now 4)");
  CHECK_EQ(SendMessageW(combo, CB_GETCURSEL, 0, 0), 9);

  // the status as the processor reports it
  send_status(controller, Status::CONNECTED, 3);
  CHECK(get_text(editor) == L"Connected");
  pump_messages(100);
  if (pictureFile)
    save_picture(parent, pictureFile);

  // the timer asks the processor, which is inactive: not connected
  pump_messages(800);
  CHECK(get_text(editor) == L"Not connected");

  CHECK(oView->removed() == kResultOk);
  CHECK(!FindWindowExW(parent, nullptr, L"VSTOrgueEditor", nullptr));
  // a value set while the window is closed must not reach it
  controller.setParamNormalized(
    VSTOrgueIDs::PARAM_CHANNEL, S::toNormalized(S::CHANNEL, 2));

  // the window can be opened again
  CHECK(oView->attached(parent, kPlatformTypeHWND) == kResultOk);
  editor = FindWindowExW(parent, nullptr, L"VSTOrgueEditor", nullptr);
  combo
    = editor ? FindWindowExW(editor, nullptr, L"COMBOBOX", nullptr) : nullptr;
  CHECK(combo && SendMessageW(combo, CB_GETCURSEL, 0, 0) == 2);
  CHECK(oView->removed() == kResultOk);
  DestroyWindow(parent);
}

static HWND create_parent() {
  return CreateWindowExW(
    0,
    L"STATIC",
    L"Host",
    WS_OVERLAPPEDWINDOW | WS_VISIBLE,
    100,
    100,
    300,
    150,
    nullptr,
    nullptr,
    GetModuleHandleW(nullptr),
    nullptr);
}

/** The host releases the view without calling removed() */
static void test_released_without_removed() {
  VSTOrgueTestPlugin plugin;
  VSTOrgueController &controller = *plugin.o_controller;
  HWND parent = create_parent();
  IPlugView *pView = controller.createView(ViewType::kEditor);

  CHECK(pView->attached(parent, kPlatformTypeHWND) == kResultOk);
  CHECK(FindWindowExW(parent, nullptr, L"VSTOrgueEditor", nullptr));
  CHECK_EQ(pView->release(), 0u);
  CHECK(!FindWindowExW(parent, nullptr, L"VSTOrgueEditor", nullptr));
  // neither the controller nor the timer reaches the deleted view
  send_status(controller, Status::CONNECTED, 3);
  pump_messages(700);
  DestroyWindow(parent);
}

/** The host destroys its window before calling removed() */
static void test_parent_destroyed_first() {
  VSTOrgueTestPlugin plugin;
  VSTOrgueController &controller = *plugin.o_controller;
  HWND parent = create_parent();
  IPtr<IPlugView> oView = owned(controller.createView(ViewType::kEditor));

  CHECK(oView->attached(parent, kPlatformTypeHWND) == kResultOk);
  DestroyWindow(parent);
  send_status(controller, Status::CONNECTED, 3);
  CHECK(oView->removed() == kResultOk);

  // the window can be opened again, also twice without removed()
  parent = create_parent();
  CHECK(oView->attached(parent, kPlatformTypeHWND) == kResultOk);
  CHECK(oView->attached(parent, kPlatformTypeHWND) == kResultOk);

  HWND editor = FindWindowExW(parent, nullptr, L"VSTOrgueEditor", nullptr);

  CHECK(editor);
  CHECK(!FindWindowExW(parent, editor, L"VSTOrgueEditor", nullptr));
  CHECK(oView->removed() == kResultOk);
  DestroyWindow(parent);
}

int main(int argc, char **argv) {
  test_window(argc > 1 ? argv[1] : nullptr);
  test_released_without_removed();
  test_parent_destroyed_first();
  return check_result();
}
