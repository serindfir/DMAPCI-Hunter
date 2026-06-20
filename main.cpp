
#define UNICODE
#define _UNICODE

#include <windows.h>
#include <setupapi.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cwctype>
#include <cstring>
#include <utility>
#include <cfgmgr32.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "cfgmgr32.lib")

struct DeviceInfo
{
    std::wstring risk;
    std::wstring name;
    std::wstring deviceClass;
    std::wstring manufacturer;
    std::wstring vendorId;
    std::wstring deviceId;
    std::wstring hardwareId;
    std::wstring presentStatus;
    bool present;
    std::wstring reason;
};

struct ButtonInfo
{
    RECT rect;
    std::wstring text;
    int id;
};

std::vector<DeviceInfo> devices;
std::vector<ButtonInfo> buttons;

std::wstring currentFilter = L"ALL";

int safeCount = 0;
int reviewCount = 0;
int unrecognizedCount = 0;
int presentCount = 0;
int removedCount = 0;
int scrollY = 0;
int starOffset = 0;
bool scanned = false;
int selectedDeviceIndex = -1;
std::vector<RECT> deviceHitRects;
std::wstring selectedDeviceText;
std::vector<std::pair<RECT, int>> deviceHuntButtonRects;

bool agreementChecked = false;
bool agreementAccepted = false;
RECT agreementCheckBox = { 0, 0, 0, 0 };
RECT agreementProceedButton = { 0, 0, 0, 0 };
RECT agreementExitButton = { 0, 0, 0, 0 };

RECT closeButtonRect = { 0, 0, 0, 0 };
RECT minimizeButtonRect = { 0, 0, 0, 0 };


std::wstring ToLower(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(),
        [](wchar_t c) { return (wchar_t)towlower(c); });
    return text;
}

bool Contains(std::wstring text, std::wstring word)
{
    return ToLower(text).find(ToLower(word)) != std::wstring::npos;
}

std::wstring ExtractID(std::wstring text, std::wstring key)
{
    size_t pos = text.find(key);

    if (pos == std::wstring::npos)
        return L"UNKNOWN";

    pos += key.length();

    if (pos + 4 <= text.length())
        return text.substr(pos, 4);

    return L"UNKNOWN";
}

std::wstring GetRegistryString(HDEVINFO deviceInfoSet, SP_DEVINFO_DATA devInfoData, DWORD property)
{
    wchar_t buffer[4096];
    DWORD dataType = 0;
    DWORD size = 0;

    if (SetupDiGetDeviceRegistryPropertyW(
        deviceInfoSet,
        &devInfoData,
        property,
        &dataType,
        (PBYTE)buffer,
        sizeof(buffer),
        &size))
    {
        return buffer;
    }

    return L"Unknown";
}

std::wstring GetRisk(std::wstring name, std::wstring hardwareId, std::wstring deviceClass, std::wstring manufacturer)
{
    std::wstring all = name + L" " + hardwareId + L" " + deviceClass + L" " + manufacturer;

    std::vector<std::wstring> safeWords =
    {
        L"intel", L"amd", L"nvidia", L"realtek", L"microsoft",
        L"qualcomm", L"broadcom", L"mediatek", L"asmedia",
        L"standard", L"pci express root", L"root port",
        L"host bridge", L"usb controller", L"sata", L"nvme",
        L"ethernet", L"wi-fi", L"wifi", L"audio", L"bluetooth",
        L"display", L"graphics", L"chipset", L"thermal",
        L"high definition audio", L"sm bus", L"system peripheral",
        L"pci-to-pci bridge"
    };

    std::vector<std::wstring> badWords =
    {
        L"unknown device", L"fpga", L"xilinx", L"altera",
        L"pcileech", L"screamer", L"enigma", L"dma",
        L"data acquisition", L"acquisition", L"custom pci"
    };

    for (auto& bad : badWords)
    {
        if (Contains(all, bad))
            return L"UNRECOGNIZED";
    }

    for (auto& safe : safeWords)
    {
        if (Contains(all, safe))
            return L"SAFE";
    }

    return L"REVIEW";
}

COLORREF RiskColor(const std::wstring& risk)
{
    if (risk == L"SAFE")
        return RGB(75, 255, 75);

    if (risk == L"REVIEW")
        return RGB(255, 190, 40);

    return RGB(255, 50, 50);
}

bool IsDevicePresent(SP_DEVINFO_DATA& devInfoData)
{
    ULONG status = 0;
    ULONG problem = 0;

    CONFIGRET cr = CM_Get_DevNode_Status(&status, &problem, devInfoData.DevInst, 0);

    if (cr == CR_SUCCESS)
        return true;

    return false;
}

void ScanPCIDevices()
{
    devices.clear();

    safeCount = 0;
    reviewCount = 0;
    unrecognizedCount = 0;
    presentCount = 0;
    removedCount = 0;
    scrollY = 0;
    scanned = true;
    selectedDeviceIndex = -1;
    selectedDeviceText.clear();

    HDEVINFO deviceInfoSet = SetupDiGetClassDevsW(
        NULL,
        NULL,
        NULL,
        DIGCF_ALLCLASSES
    );

    if (deviceInfoSet == INVALID_HANDLE_VALUE)
    {
        MessageBoxW(NULL, L"Failed to read PCI devices.", L"Error", MB_OK);
        return;
    }

    SP_DEVINFO_DATA devInfoData;
    devInfoData.cbSize = sizeof(SP_DEVINFO_DATA);

    DWORD index = 0;

    while (SetupDiEnumDeviceInfo(deviceInfoSet, index, &devInfoData))
    {
        index++;

        wchar_t instanceId[4096];

        if (!SetupDiGetDeviceInstanceIdW(deviceInfoSet, &devInfoData, instanceId, 4096, NULL))
            continue;

        std::wstring hardwareId = instanceId;

        if (hardwareId.find(L"PCI\\") != 0)
            continue;

        DeviceInfo d;

        d.hardwareId = hardwareId;
        d.present = IsDevicePresent(devInfoData);
        d.presentStatus = d.present ? L"PRESENT / PLUGGED IN" : L"REMOVED / NOT PRESENT";

        if (d.present)
            presentCount++;
        else
            removedCount++;

        d.name = GetRegistryString(deviceInfoSet, devInfoData, SPDRP_FRIENDLYNAME);

        if (d.name == L"Unknown")
            d.name = GetRegistryString(deviceInfoSet, devInfoData, SPDRP_DEVICEDESC);

        d.deviceClass = GetRegistryString(deviceInfoSet, devInfoData, SPDRP_CLASS);
        d.manufacturer = GetRegistryString(deviceInfoSet, devInfoData, SPDRP_MFG);
        d.vendorId = ExtractID(hardwareId, L"VEN_");
        d.deviceId = ExtractID(hardwareId, L"DEV_");
        d.risk = GetRisk(d.name, d.hardwareId, d.deviceClass, d.manufacturer);

        if (d.risk == L"SAFE")
        {
            safeCount++;
            d.reason = L"Common normal PCI hardware/vendor.";
        }
        else if (d.risk == L"REVIEW")
        {
            reviewCount++;
            d.reason = L"Not confirmed bad. Manually verify Vendor ID and Device ID.";
        }
        else
        {
            unrecognizedCount++;
            d.reason = L"Unknown, FPGA, DMA, custom, or unusual PCI wording.";
        }

        devices.push_back(d);
    }

    SetupDiDestroyDeviceInfoList(deviceInfoSet);
}


std::wstring BuildDeviceCopyText(const DeviceInfo& d)
{
    std::wstring out;
    out += L"Risk: " + d.risk + L"\r\n";
    out += L"Name: " + d.name + L"\r\n";
    out += L"Class: " + d.deviceClass + L"\r\n";
    out += L"Manufacturer: " + d.manufacturer + L"\r\n";
    out += L"Vendor ID: VEN_" + d.vendorId + L"\r\n";
    out += L"Device ID: DEV_" + d.deviceId + L"\r\n";
    out += L"Hardware ID: " + d.hardwareId + L"\r\n";
    out += L"Connection Status: " + d.presentStatus + L"\r\n";
    out += L"Device Hunt Search: VEN_" + d.vendorId + L" DEV_" + d.deviceId + L"\r\n";
    out += L"Reason: " + d.reason + L"\r\n";
    return out;
}

void CopyTextToClipboard(HWND hwnd, const std::wstring& text)
{
    if (text.empty())
        return;

    if (!OpenClipboard(hwnd))
        return;

    EmptyClipboard();

    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);

    if (hMem)
    {
        void* ptr = GlobalLock(hMem);
        if (ptr)
        {
            memcpy(ptr, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        }
        else
        {
            GlobalFree(hMem);
        }
    }

    CloseClipboard();
}


std::wstring CleanDeviceHuntId(const std::wstring& id)
{
    if (id.empty() || id == L"UNKNOWN")
        return L"any";

    return id;
}

std::wstring BuildDeviceHuntUrl(const DeviceInfo& d)
{
    std::wstring vendor = CleanDeviceHuntId(d.vendorId);
    std::wstring device = CleanDeviceHuntId(d.deviceId);

    return L"https://devicehunt.com/search/type/pci/vendor/" + vendor + L"/device/" + device;
}

void OpenDeviceHunt(const DeviceInfo& d)
{
    std::wstring url = BuildDeviceHuntUrl(d);
    ShellExecuteW(NULL, L"open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void DrawTextSimple(HDC hdc, std::wstring text, int x, int y, COLORREF color, int size = 18, int weight = FW_NORMAL)
{
    HFONT font = CreateFontW(
        size,
        0,
        0,
        0,
        weight,
        FALSE,
        FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY,
        DEFAULT_PITCH,
        L"Consolas"
    );

    HFONT oldFont = (HFONT)SelectObject(hdc, font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    TextOutW(hdc, x, y, text.c_str(), (int)text.length());

    SelectObject(hdc, oldFont);
    DeleteObject(font);
}


std::wstring FitTextToWidth(HDC hdc, const std::wstring& text, int maxWidth, int size = 16, int weight = FW_NORMAL)
{
    HFONT font = CreateFontW(
        size,
        0,
        0,
        0,
        weight,
        FALSE,
        FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY,
        DEFAULT_PITCH,
        L"Consolas"
    );

    HFONT oldFont = (HFONT)SelectObject(hdc, font);

    std::wstring out = text;
    SIZE textSize = {};

    while (!out.empty())
    {
        GetTextExtentPoint32W(hdc, out.c_str(), (int)out.length(), &textSize);

        if (textSize.cx <= maxWidth)
            break;

        out.pop_back();
    }

    SelectObject(hdc, oldFont);
    DeleteObject(font);

    if (out.length() < text.length() && out.length() > 3)
    {
        out.pop_back();
        out.pop_back();
        out.pop_back();
        out += L"...";
    }

    return out;
}

void DrawTextClipped(HDC hdc, const std::wstring& text, int x, int y, int maxWidth, COLORREF color, int size = 16, int weight = FW_NORMAL)
{
    DrawTextSimple(hdc, FitTextToWidth(hdc, text, maxWidth, size, weight), x, y, color, size, weight);
}



void DrawTextInRectCentered(HDC hdc, const std::wstring& text, RECT rect, COLORREF color, int size = 16, int weight = FW_BOLD)
{
    HFONT font = CreateFontW(
        size,
        0,
        0,
        0,
        weight,
        FALSE,
        FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY,
        DEFAULT_PITCH,
        L"Consolas"
    );

    HFONT oldFont = (HFONT)SelectObject(hdc, font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);

    SIZE textSize = {};
    GetTextExtentPoint32W(hdc, text.c_str(), (int)text.length(), &textSize);

    int x = rect.left + ((rect.right - rect.left) - textSize.cx) / 2;
    int y = rect.top + ((rect.bottom - rect.top) - textSize.cy) / 2;

    TextOutW(hdc, x, y, text.c_str(), (int)text.length());

    SelectObject(hdc, oldFont);
    DeleteObject(font);
}



void DrawCenteredText(HWND hwnd, HDC hdc, const std::wstring& text, int y, COLORREF color, int size = 18, int weight = FW_NORMAL)
{
    HFONT font = CreateFontW(
        size,
        0,
        0,
        0,
        weight,
        FALSE,
        FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY,
        DEFAULT_PITCH,
        L"Consolas"
    );

    HFONT oldFont = (HFONT)SelectObject(hdc, font);

    SIZE textSize = {};
    GetTextExtentPoint32W(hdc, text.c_str(), (int)text.length(), &textSize);

    RECT client;
    GetClientRect(hwnd, &client);

    int x = (client.right - textSize.cx) / 2;

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    TextOutW(hdc, x, y, text.c_str(), (int)text.length());

    SelectObject(hdc, oldFont);
    DeleteObject(font);
}

void DrawPanel(HDC hdc, int x, int y, int w, int h, COLORREF border = RGB(150, 0, 0))
{
    HBRUSH brush = CreateSolidBrush(RGB(8, 8, 10));
    HPEN pen = CreatePen(PS_SOLID, 1, border);

    HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, brush);
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);

    RoundRect(hdc, x, y, x + w, y + h, 12, 12);

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);

    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawGlowLine(HDC hdc, int x1, int y1, int x2, int y2)
{
    HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 20, 20));
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);

    MoveToEx(hdc, x1, y1, NULL);
    LineTo(hdc, x2, y2);

    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

void DrawStars(HDC hdc, int width)
{
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(120, 0, 0));
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);

    for (int i = 0; i < 90; i++)
    {
        int x = (i * 97 + starOffset * 3) % width;
        int y = (i * 53 + starOffset) % 175;

        SetPixel(hdc, x, y, RGB(200, 0, 0));

        if (i % 8 == 0)
        {
            MoveToEx(hdc, x, y, NULL);
            LineTo(hdc, x + 32, y + 17);
        }
    }

    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

void AddButton(int x, int y, int w, int h, std::wstring text, int id)
{
    ButtonInfo b;
    b.rect = { x, y, x + w, y + h };
    b.text = text;
    b.id = id;
    buttons.push_back(b);
}

void DrawButton(HDC hdc, ButtonInfo b)
{
    COLORREF border = RGB(130, 0, 0);
    COLORREF text = RGB(240, 240, 240);

    if ((b.text == L"SHOW SAFE" && currentFilter == L"SAFE") ||
        (b.text == L"SHOW REVIEW" && currentFilter == L"REVIEW") ||
        (b.text == L"UNRECOGNIZED" && currentFilter == L"UNRECOGNIZED") ||
        (b.text == L"SHOW ALL" && currentFilter == L"ALL") ||
        (b.text == L"REMOVED" && currentFilter == L"REMOVED"))
    {
        border = RGB(255, 40, 40);
        text = RGB(255, 70, 70);
    }

    DrawPanel(
        hdc,
        b.rect.left,
        b.rect.top,
        b.rect.right - b.rect.left,
        b.rect.bottom - b.rect.top,
        border
    );

    DrawTextInRectCentered(hdc, b.text, b.rect, text, 16, FW_BOLD);
}

bool ShouldShow(const DeviceInfo& d)
{
    if (currentFilter == L"ALL")
        return true;

    if (currentFilter == L"REMOVED")
        return !d.present;

    return d.risk == currentFilter;
}

int CountVisibleDevices()
{
    int count = 0;
    for (const auto& d : devices)
    {
        if (ShouldShow(d))
            count++;
    }
    return count;
}

void ClampScrollToContent(HWND hwnd)
{
    RECT client;
    GetClientRect(hwnd, &client);

    // Keep the cards inside the device panel with padding so borders never
    // collide with the outer red panel border while scrolling.
    const int clipTop = 275;
    const int clipBottom = client.bottom - 50;
    const int cardHeight = 420;
    const int cardSpacing = 455;

    int visibleHeight = clipBottom - clipTop;
    int total = CountVisibleDevices();

    int contentHeight = 0;
    if (total > 0)
        contentHeight = cardHeight + ((total - 1) * cardSpacing);

    int maxScroll = contentHeight - visibleHeight;

    if (maxScroll < 0)
        maxScroll = 0;

    if (scrollY < 0)
        scrollY = 0;

    if (scrollY > maxScroll)
        scrollY = maxScroll;
}

void DrawStats(HDC hdc)
{
    DrawPanel(hdc, 25, 215, 260, 285);

    DrawTextSimple(hdc, L"STATISTICS", 45, 235, RGB(255, 40, 40), 18, FW_BOLD);

    DrawTextSimple(hdc, L"SAFE", 50, 280, RGB(75, 255, 75), 17, FW_BOLD);
    DrawTextSimple(hdc, std::to_wstring(safeCount), 220, 280, RGB(240, 240, 240), 17, FW_BOLD);

    DrawTextSimple(hdc, L"REVIEW", 50, 320, RGB(255, 190, 40), 17, FW_BOLD);
    DrawTextSimple(hdc, std::to_wstring(reviewCount), 220, 320, RGB(240, 240, 240), 17, FW_BOLD);

    DrawTextSimple(hdc, L"UNRECOGNIZED", 50, 360, RGB(255, 50, 50), 17, FW_BOLD);
    DrawTextSimple(hdc, std::to_wstring(unrecognizedCount), 220, 360, RGB(240, 240, 240), 17, FW_BOLD);

    DrawTextSimple(hdc, L"PRESENT", 50, 400, RGB(75, 255, 75), 17, FW_BOLD);
    DrawTextSimple(hdc, std::to_wstring(presentCount), 220, 400, RGB(240, 240, 240), 17, FW_BOLD);

    DrawTextSimple(hdc, L"REMOVED", 50, 435, RGB(255, 80, 80), 17, FW_BOLD);
    DrawTextSimple(hdc, std::to_wstring(removedCount), 220, 435, RGB(240, 240, 240), 17, FW_BOLD);

    DrawTextSimple(hdc, L"TOTAL", 50, 465, RGB(180, 180, 180), 17, FW_BOLD);
    DrawTextSimple(hdc, std::to_wstring((int)devices.size()), 220, 465, RGB(240, 240, 240), 17, FW_BOLD);
}

void DrawHelpPanel(HDC hdc, int bottom)
{
    DrawPanel(hdc, 25, 525, 260, 220);

    DrawTextSimple(hdc, L"TOOL INFO", 45, 545, RGB(255, 40, 40), 18, FW_BOLD);
    DrawTextSimple(hdc, L"Tool: DMA PCI Detector", 45, 585, RGB(210, 210, 210), 15);
    DrawTextSimple(hdc, L"Made By: Serin", 45, 610, RGB(210, 210, 210), 15);
    DrawTextSimple(hdc, L"Discord: stringexplorer", 45, 635, RGB(255, 55, 55), 15);
    DrawTextSimple(hdc, L"Status:", 45, 670, RGB(210, 210, 210), 15);

    if (scanned)
        DrawTextSimple(hdc, L"Scan complete", 115, 670, RGB(75, 255, 75), 15, FW_BOLD);
    else
        DrawTextSimple(hdc, L"Not scanned", 115, 670, RGB(255, 190, 40), 15, FW_BOLD);

}

void DrawDeviceCard(HDC hdc, const DeviceInfo& d, int x, int y, int w, int h, bool selected)
{
    DrawPanel(hdc, x, y, w, h, selected ? RGB(255, 70, 70) : RGB(95, 0, 0));

    COLORREF riskColor = RiskColor(d.risk);

    // Draw risk tag in its own top-left area.
    // Labels start farther right so SAFE/REVIEW/UNRECOGNIZED never touches Name.
    DrawTextSimple(hdc, L"[ " + d.risk + L" ]", x + 25, y + 30, riskColor, 17, FW_BOLD);

    int labelX = x + 135;
    int valueX = x + 270;
    int lineY = y + 40;
    int step = 34;

    int rightPadding = 40;
    int maxValueWidth = w - (valueX - x) - rightPadding;

    DrawTextSimple(hdc, L"Name:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, d.name, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Class:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, d.deviceClass, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Manufacturer:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, d.manufacturer, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Vendor ID:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, L"VEN_" + d.vendorId, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Device ID:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, L"DEV_" + d.deviceId, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Hardware:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, d.hardwareId, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Status:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, d.presentStatus, valueX, lineY, maxValueWidth, d.present ? RGB(75, 255, 75) : RGB(255, 80, 80), 16, FW_BOLD);
    lineY += step;

    DrawTextSimple(hdc, L"Device Hunt:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, L"Search -> VEN_" + d.vendorId + L" DEV_" + d.deviceId, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);
    lineY += step;

    DrawTextSimple(hdc, L"Reason:", labelX, lineY, RGB(255, 50, 50), 16, FW_BOLD);
    DrawTextClipped(hdc, d.reason, valueX, lineY, maxValueWidth, RGB(230, 230, 230), 16);

    int huntButtonW = 260;
    int huntButtonH = 38;
    int huntButtonX = x + w - huntButtonW - 30;
    int huntButtonY = y + h - 55;

    DrawPanel(hdc, huntButtonX, huntButtonY, huntButtonW, huntButtonH, RGB(255, 40, 40));
    DrawTextSimple(hdc, L"OPEN IN DEVICE HUNT", huntButtonX + 22, huntButtonY + 11, RGB(255, 255, 255), 15, FW_BOLD);

    if (selected)
        DrawTextSimple(hdc, L"SELECTED - CTRL+C copies info", x + 25, y + h - 42, RGB(255, 80, 80), 15, FW_BOLD);
}


void DrawWindowControls(HWND hwnd, HDC hdc)
{
    RECT client;
    GetClientRect(hwnd, &client);

    closeButtonRect = { client.right - 55, 18, client.right - 20, 50 };
    minimizeButtonRect = { client.right - 100, 18, client.right - 65, 50 };

    DrawPanel(
        hdc,
        minimizeButtonRect.left,
        minimizeButtonRect.top,
        minimizeButtonRect.right - minimizeButtonRect.left,
        minimizeButtonRect.bottom - minimizeButtonRect.top,
        RGB(120, 0, 0)
    );

    DrawTextSimple(hdc, L"_", minimizeButtonRect.left + 12, minimizeButtonRect.top + 3, RGB(240, 240, 240), 24, FW_BOLD);

    DrawPanel(
        hdc,
        closeButtonRect.left,
        closeButtonRect.top,
        closeButtonRect.right - closeButtonRect.left,
        closeButtonRect.bottom - closeButtonRect.top,
        RGB(200, 0, 0)
    );

    DrawTextSimple(hdc, L"X", closeButtonRect.left + 9, closeButtonRect.top + 6, RGB(255, 80, 80), 22, FW_BOLD);
}


void DrawAgreementScreen(HWND hwnd, HDC hdc)
{
    RECT client;
    GetClientRect(hwnd, &client);

    int width = client.right;
    int height = client.bottom;

    HBRUSH bg = CreateSolidBrush(RGB(2, 2, 4));
    FillRect(hdc, &client, bg);
    DeleteObject(bg);

    DrawStars(hdc, width);

    DrawCenteredText(hwnd, hdc, L"DMA PCI DETECTOR", 60, RGB(255, 60, 60), 52, FW_BOLD);
    DrawCenteredText(hwnd, hdc, L"Made By: Serin", 125, RGB(210, 210, 210), 18, FW_BOLD);
    DrawCenteredText(hwnd, hdc, L"Discord: stringexplorer", 153, RGB(255, 40, 40), 18, FW_BOLD);
    DrawWindowControls(hwnd, hdc);

    DrawGlowLine(hdc, 80, 200, width - 80, 200);

    int panelW = 860;
    int panelH = 430;
    int panelX = (width - panelW) / 2;
    int panelY = 240;

    DrawPanel(hdc, panelX, panelY, panelW, panelH, RGB(180, 0, 0));

    DrawTextSimple(hdc, L"AGREEMENT REQUIRED", panelX + 40, panelY + 35, RGB(255, 50, 50), 26, FW_BOLD);

    DrawTextSimple(hdc, L"Before using this tool, read and accept the agreement below.", panelX + 40, panelY + 85, RGB(220, 220, 220), 17);
    DrawTextSimple(hdc, L"This detector is for educational, DFIR, and authorized security review only.", panelX + 40, panelY + 125, RGB(200, 200, 200), 16);
    DrawTextSimple(hdc, L"It flags PCI devices as SAFE, REVIEW, or UNRECOGNIZED based on visible device data.", panelX + 40, panelY + 155, RGB(200, 200, 200), 16);
    DrawTextSimple(hdc, L"It does not prove DMA activity by itself. Manual verification is still required.", panelX + 40, panelY + 185, RGB(255, 190, 40), 16, FW_BOLD);
    DrawTextSimple(hdc, L"Only scan systems you own or have permission to investigate.", panelX + 40, panelY + 215, RGB(255, 80, 80), 16, FW_BOLD);

    agreementCheckBox = { panelX + 40, panelY + 270, panelX + 62, panelY + 292 };

    HBRUSH checkBrush = CreateSolidBrush(RGB(5, 5, 7));
    HPEN checkPen = CreatePen(PS_SOLID, 2, agreementChecked ? RGB(70, 255, 70) : RGB(255, 60, 60));

    HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, checkBrush);
    HPEN oldPen = (HPEN)SelectObject(hdc, checkPen);

    Rectangle(hdc, agreementCheckBox.left, agreementCheckBox.top, agreementCheckBox.right, agreementCheckBox.bottom);

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);

    DeleteObject(checkBrush);
    DeleteObject(checkPen);

    if (agreementChecked)
    {
        DrawTextSimple(hdc, L"X", agreementCheckBox.left + 4, agreementCheckBox.top - 2, RGB(70, 255, 70), 22, FW_BOLD);
    }

    DrawTextSimple(hdc, L"I agree and understand this tool is for authorized use only.",
        panelX + 75, panelY + 267, RGB(230, 230, 230), 16, FW_BOLD);

    agreementProceedButton = { panelX + 40, panelY + 335, panelX + 300, panelY + 385 };
    agreementExitButton = { panelX + 320, panelY + 335, panelX + 500, panelY + 385 };

    DrawPanel(hdc,
        agreementProceedButton.left,
        agreementProceedButton.top,
        agreementProceedButton.right - agreementProceedButton.left,
        agreementProceedButton.bottom - agreementProceedButton.top,
        agreementChecked ? RGB(255, 40, 40) : RGB(80, 0, 0));

    DrawTextSimple(hdc,
        L"PROCEED TO SCANNER",
        agreementProceedButton.left + 28,
        agreementProceedButton.top + 15,
        agreementChecked ? RGB(255, 255, 255) : RGB(110, 110, 110),
        16,
        FW_BOLD);

    DrawPanel(hdc,
        agreementExitButton.left,
        agreementExitButton.top,
        agreementExitButton.right - agreementExitButton.left,
        agreementExitButton.bottom - agreementExitButton.top,
        RGB(120, 0, 0));

    DrawTextSimple(hdc,
        L"EXIT",
        agreementExitButton.left + 65,
        agreementExitButton.top + 15,
        RGB(240, 240, 240),
        16,
        FW_BOLD);

    DrawTextSimple(hdc, L"Tip: click the checkbox first, then click PROCEED TO SCANNER.",
        panelX + 40, panelY + 405, RGB(150, 150, 150), 14);
}


void DrawUI(HWND hwnd, HDC hdc)
{
    RECT client;
    GetClientRect(hwnd, &client);

    int width = client.right;
    int height = client.bottom;

    HBRUSH bg = CreateSolidBrush(RGB(2, 2, 4));
    FillRect(hdc, &client, bg);
    DeleteObject(bg);

    DrawStars(hdc, width);

    DrawCenteredText(hwnd, hdc, L"DMA PCI DETECTOR", 28, RGB(255, 60, 60), 46, FW_BOLD);
    DrawCenteredText(hwnd, hdc, L"Made By: Serin", 82, RGB(210, 210, 210), 16, FW_BOLD);
    DrawCenteredText(hwnd, hdc, L"Discord: stringexplorer", 106, RGB(255, 40, 40), 16, FW_BOLD);
    DrawWindowControls(hwnd, hdc);

    DrawGlowLine(hdc, 25, 190, width - 25, 190);

    buttons.clear();

    int buttonY = 140;
    int gap = 16;

    int startW = 155;
    int managerW = 165;
    int allW = 115;
    int safeW = 120;
    int reviewW = 135;
    int unrecognizedW = 155;
    int removedW = 130;

    int buttonTotalWidth =
        startW + managerW + allW + safeW + reviewW + unrecognizedW + removedW + (gap * 6);

    int buttonStartX = (width - buttonTotalWidth) / 2;

    AddButton(buttonStartX, buttonY, startW, 42, L"START DETECTION", 1);
    AddButton(buttonStartX + startW + gap, buttonY, managerW, 42, L"DEVICE MANAGER", 2);
    AddButton(buttonStartX + startW + managerW + (gap * 2), buttonY, allW, 42, L"SHOW ALL", 4);
    AddButton(buttonStartX + startW + managerW + allW + (gap * 3), buttonY, safeW, 42, L"SHOW SAFE", 5);
    AddButton(buttonStartX + startW + managerW + allW + safeW + (gap * 4), buttonY, reviewW, 42, L"SHOW REVIEW", 6);
    AddButton(buttonStartX + startW + managerW + allW + safeW + reviewW + (gap * 5), buttonY, unrecognizedW, 42, L"UNRECOGNIZED", 7);
    AddButton(buttonStartX + startW + managerW + allW + safeW + reviewW + unrecognizedW + (gap * 6), buttonY, removedW, 42, L"REMOVED", 8);

    for (auto& b : buttons)
        DrawButton(hdc, b);

    DrawStats(hdc);
    DrawHelpPanel(hdc, height);

    DrawPanel(hdc, 310, 215, width - 335, height - 245);
    DrawTextSimple(hdc, L"DETECTED PCI DEVICES", 330, 235, RGB(255, 40, 40), 18, FW_BOLD);

    if (!scanned)
    {
        DrawTextSimple(hdc, L"Click START DETECTION to scan PCI devices.", 350, 315, RGB(220, 220, 220), 20, FW_BOLD);
        DrawTextSimple(hdc, L"This forensic tool filters PCI devices directly inside the app.", 350, 355, RGB(160, 160, 160), 15);

        DrawTextSimple(hdc, L"WHAT THE RESULTS MEAN", 350, 410, RGB(255, 40, 40), 18, FW_BOLD);

        DrawTextSimple(hdc, L"SAFE: Common known PCI hardware. Usually normal, but still verify serious cases.", 350, 450, RGB(75, 255, 75), 15, FW_BOLD);
        DrawTextSimple(hdc, L"REVIEW: Not confirmed bad. Check the Vendor ID and Device ID in Device Hunt.", 350, 485, RGB(255, 190, 40), 15, FW_BOLD);
        DrawTextSimple(hdc, L"UNRECOGNIZED: Unknown, custom, FPGA, DMA, or unusual PCI wording. Investigate first.", 350, 520, RGB(255, 50, 50), 15, FW_BOLD);

        DrawTextSimple(hdc, L"WHAT TO DO", 350, 575, RGB(255, 40, 40), 18, FW_BOLD);
        DrawTextSimple(hdc, L"1. Click START DETECTION.", 350, 615, RGB(210, 210, 210), 15);
        DrawTextSimple(hdc, L"2. Use OPEN IN DEVICE HUNT on REVIEW or UNRECOGNIZED devices.", 350, 645, RGB(210, 210, 210), 15);
        DrawTextSimple(hdc, L"3. PRESENT = detected now. REMOVED = remembered by Windows, not plugged in now.", 350, 675, RGB(210, 210, 210), 15);
        DrawTextSimple(hdc, L"4. REMOVED tab shows previously installed PCI devices not currently connected.", 350, 705, RGB(210, 210, 210), 15);
        DrawTextSimple(hdc, L"5. Do not call something malicious from this tool alone. Use it for triage.", 350, 735, RGB(255, 190, 40), 15, FW_BOLD);
        return;
    }

    ClampScrollToContent(hwnd);

    const int clipTop = 275;
    const int clipBottom = height - 50;
    const int cardX = 350;
    const int cardYStart = 300;
    const int cardHeight = 420;
    const int cardSpacing = 455;

    int y = cardYStart - scrollY;
    int shown = 0;
    int deviceIndex = 0;
    deviceHitRects.clear();
    deviceHuntButtonRects.clear();

    for (auto& d : devices)
    {
        if (!ShouldShow(d))
        {
            deviceIndex++;
            continue;
        }

        RECT hit = { cardX, y, width - 60, y + cardHeight };

        // Draw cards when any part is visible inside the device panel.
        // A clipping region keeps card borders/text inside the red panel.
        if ((y + cardHeight) >= clipTop && y <= clipBottom)
        {
            int cardW = width - 445;
            RECT huntButton = { cardX + cardW - 260 - 30, y + cardHeight - 60, cardX + cardW - 30, y + cardHeight - 22 };

            deviceHitRects.push_back(hit);
            deviceHuntButtonRects.push_back(std::make_pair(huntButton, deviceIndex));

            SaveDC(hdc);
            IntersectClipRect(hdc, 320, clipTop, width - 45, clipBottom);
            DrawDeviceCard(hdc, d, cardX, y, cardW, cardHeight, deviceIndex == selectedDeviceIndex);
            RestoreDC(hdc, -1);
        }

        y += cardSpacing;
        shown++;
        deviceIndex++;
    }


}

void HitButton(HWND hwnd, int id)
{
    if (id == 1)
    {
        ScanPCIDevices();
        currentFilter = L"ALL";
    }
    else if (id == 2)
    {
        ShellExecuteW(NULL, L"open", L"devmgmt.msc", NULL, NULL, SW_SHOW);
    }
    else if (id == 4)
    {
        currentFilter = L"ALL";
        scrollY = 0;
    }
    else if (id == 5)
    {
        currentFilter = L"SAFE";
        scrollY = 0;
    }
    else if (id == 6)
    {
        currentFilter = L"REVIEW";
        scrollY = 0;
    }
    else if (id == 7)
    {
        currentFilter = L"UNRECOGNIZED";
        scrollY = 0;
    }
    else if (id == 8)
    {
        currentFilter = L"REMOVED";
        scrollY = 0;
    }

    ClampScrollToContent(hwnd);
    InvalidateRect(hwnd, NULL, TRUE);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
        SetTimer(hwnd, 1, 70, NULL);
        break;

    case WM_TIMER:
        starOffset += 2;
        InvalidateRect(hwnd, NULL, FALSE);
        break;

    case WM_MOUSEWHEEL:
    {
        if (!agreementAccepted)
            break;

        int delta = GET_WHEEL_DELTA_WPARAM(wParam);

        if (delta < 0)
            scrollY += 80;
        else
            scrollY -= 80;

        ClampScrollToContent(hwnd);

        InvalidateRect(hwnd, NULL, TRUE);
        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_LBUTTONDOWN:
    {
        int x = LOWORD(lParam);
        int y = HIWORD(lParam);

        if (x >= closeButtonRect.left && x <= closeButtonRect.right &&
            y >= closeButtonRect.top && y <= closeButtonRect.bottom)
        {
            PostQuitMessage(0);
            break;
        }

        if (x >= minimizeButtonRect.left && x <= minimizeButtonRect.right &&
            y >= minimizeButtonRect.top && y <= minimizeButtonRect.bottom)
        {
            ShowWindow(hwnd, SW_MINIMIZE);
            break;
        }

        if (y >= 0 && y <= 90)
        {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            break;
        }

        if (!agreementAccepted)
        {
            if (x >= agreementCheckBox.left && x <= agreementCheckBox.right &&
                y >= agreementCheckBox.top && y <= agreementCheckBox.bottom)
            {
                agreementChecked = !agreementChecked;
                InvalidateRect(hwnd, NULL, TRUE);
                break;
            }

            if (x >= agreementProceedButton.left && x <= agreementProceedButton.right &&
                y >= agreementProceedButton.top && y <= agreementProceedButton.bottom)
            {
                if (agreementChecked)
                {
                    agreementAccepted = true;
                    InvalidateRect(hwnd, NULL, TRUE);
                }
                else
                {
                    MessageBoxW(hwnd, L"You must check the agreement box first.", L"Agreement Required", MB_OK | MB_ICONWARNING);
                }
                break;
            }

            if (x >= agreementExitButton.left && x <= agreementExitButton.right &&
                y >= agreementExitButton.top && y <= agreementExitButton.bottom)
            {
                PostQuitMessage(0);
                break;
            }

            break;
        }

        bool clickedButton = false;

        for (auto& b : buttons)
        {
            if (x >= b.rect.left && x <= b.rect.right &&
                y >= b.rect.top && y <= b.rect.bottom)
            {
                HitButton(hwnd, b.id);
                clickedButton = true;
                break;
            }
        }

        if (!clickedButton && scanned)
        {
            bool openedDeviceHunt = false;

            for (const auto& hb : deviceHuntButtonRects)
            {
                RECT r = hb.first;
                int index = hb.second;

                if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
                {
                    if (index >= 0 && index < (int)devices.size())
                    {
                        selectedDeviceIndex = index;
                        selectedDeviceText = BuildDeviceCopyText(devices[index]);
                        CopyTextToClipboard(hwnd, selectedDeviceText);
                        OpenDeviceHunt(devices[index]);
                        InvalidateRect(hwnd, NULL, TRUE);
                    }

                    openedDeviceHunt = true;
                    break;
                }
            }

            if (!openedDeviceHunt)
            {
                RECT client;
                GetClientRect(hwnd, &client);
                int width = client.right;

                int cardY = 300 - scrollY;
                int index = 0;

                for (auto& d : devices)
                {
                    if (!ShouldShow(d))
                    {
                        index++;
                        continue;
                    }

                    RECT r = { 350, cardY, width - 95, cardY + 420 };

                    if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
                    {
                        selectedDeviceIndex = index;
                        selectedDeviceText = BuildDeviceCopyText(d);
                        CopyTextToClipboard(hwnd, selectedDeviceText);
                        InvalidateRect(hwnd, NULL, TRUE);
                        break;
                    }

                    cardY += 455;
                    index++;
                }
            }
        }

        break;
    }


    case WM_KEYDOWN:
    {
        if (wParam == VK_ESCAPE)
        {
            PostQuitMessage(0);
            break;
        }

        if ((GetKeyState(VK_CONTROL) & 0x8000) && (wParam == 'C'))
        {
            CopyTextToClipboard(hwnd, selectedDeviceText);
        }
        break;
    }

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT client;
        GetClientRect(hwnd, &client);
        int width = client.right - client.left;
        int height = client.bottom - client.top;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBitmap = CreateCompatibleBitmap(hdc, width, height);
        HBITMAP oldBitmap = (HBITMAP)SelectObject(memDC, memBitmap);

        if (!agreementAccepted)
            DrawAgreementScreen(hwnd, memDC);
        else
            DrawUI(hwnd, memDC);

        BitBlt(hdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);

        SelectObject(memDC, oldBitmap);
        DeleteObject(memBitmap);
        DeleteDC(memDC);

        EndPaint(hwnd, &ps);
        break;
    }

    case WM_DESTROY:
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    const wchar_t CLASS_NAME[] = L"DMAPciDetectorFuturistic";

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);

    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(
        0,
        CLASS_NAME,
        L"DMA PCI Detector",
        WS_POPUP | WS_VISIBLE,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        1400,
        820,
        NULL,
        NULL,
        hInstance,
        NULL
    );

    if (hwnd == NULL)
        return 0;

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg = {};

    while (GetMessageW(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return 0;
}