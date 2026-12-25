// Кодировка: Юникод (UTF-8, с сигнатурой) - кодовая страница 65001

/**
 * @file d2d_console.hpp
 * @if LANG_RU
 * @brief Автономная header-only графическая консоль для Windows на базе Direct2D + DirectWrite.
 *
 * Поддерживает смешанный мультиязычный текст (кириллица, армянский, японский и др.),
 * цветные эмодзи (`D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT`), сворачиваемые иерархические блоки (`+/-`),
 * кликабельные ссылки, нумерацию строк, перенос длинных строк (WordWrap), тёмную и светлую темы
 * (с обновлением заголовка окна через DWM), сохранение параметров в `.ini` и Zero-Copy доступ к буферу.
 * @endif
 * @if LANG_EN
 * @brief Standalone header-only Windows graphical console powered by Direct2D + DirectWrite.
 *
 * Supports mixed multilingual text (Cyrillic, Armenian, Japanese, etc.), color emoji
 * (`D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT`), collapsible hierarchical blocks (`+/-`),
 * clickable hyperlinks, line numbers, word wrapping, dark/light themes (with DWM title bar styling),
 * `.ini` settings persistence, and zero-copy buffer access.
 * @endif
 *
 * @author Andrey Moskvin (@moskvin73)
 * @copyright (c) 2026 Andrey Moskvin. MIT License.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>
#include <algorithm>
#include <type_traits>
#include <cwctype>
#include <cstdint>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwmapi.lib")

/**
 * @if LANG_RU
 * @brief Семантические цвета текста для вывода в ::D2DConsole.
 * @endif
 * @if LANG_EN
 * @brief Semantic text colors for ::D2DConsole output.
 * @endif
 */
enum class ConsoleColor {
    Default = 0, /**< @if LANG_RU Основной цвет текста текущей темы. @endif @if LANG_EN Default foreground text color of the active theme. @endif */
    Info,        /**< @if LANG_RU Информационные сообщения (голубой). @endif @if LANG_EN Informational messages (cyan/blue). @endif */
    Warning,     /**< @if LANG_RU Предупреждения (жёлтый/янтарный). @endif @if LANG_EN Warnings (yellow/amber). @endif */
    Error,       /**< @if LANG_RU Ошибки (красный). @endif @if LANG_EN Errors (red). @endif */
    Success,     /**< @if LANG_RU Успешное завершение (зелёный). @endif @if LANG_EN Success messages (green). @endif */
    Muted,       /**< @if LANG_RU Приглушённый вспомогательный текст (серый). @endif @if LANG_EN Muted secondary text (gray). @endif */
    Link         /**< @if LANG_RU Кликабельная гиперссылка с подчёркиванием. @endif @if LANG_EN Clickable underlined hyperlink. @endif */
};

/**
 * @if LANG_RU
 * @brief Цветовая тема оформления консоли и заголовка окна.
 * @endif
 * @if LANG_EN
 * @brief Visual color theme for the console and window title bar.
 * @endif
 */
enum class ConsoleThemeMode {
    Dark = 0,  /**< @if LANG_RU Тёмная тема оформления. @endif @if LANG_EN Dark color theme. @endif */
    Light = 1  /**< @if LANG_RU Светлая тема оформления. @endif @if LANG_EN Light color theme. @endif */
};

/**
 * @if LANG_RU
 * @brief Потокобезопасная графическая консоль на базе Direct2D и DirectWrite.
 *
 * Может работать как самостоятельное окно в выделенном UI-потоке (createStandalone()),
 * так и встраиваться в существующее окно как дочерний элемент управления `WS_CHILD` (createChild()).
 * @endif
 * @if LANG_EN
 * @brief Thread-safe graphical console powered by Direct2D and DirectWrite.
 *
 * Can run either as a standalone window on a dedicated UI thread (createStandalone())
 * or be embedded into an existing parent window as a `WS_CHILD` control (createChild()).
 * @endif
 */
class D2DConsole {
public:
    /**
     * @if LANG_RU @brief Обработчик двойного клика по кликабельной ссылке (`payload` — скрытые данные, `text` — видимый текст). @endif
     * @if LANG_EN @brief Callback invoked on hyperlink double-click (`payload` — hidden metadata, `text` — visible label). @endif
     */
    using LinkCallback = std::function<void(std::wstring_view payload, std::wstring_view text)>;

    /**
     * @if LANG_RU @brief Перехватчик нажатий клавиш (`WM_KEYDOWN`); возвращает `true`, если событие обработано. @endif
     * @if LANG_EN @brief Key-down hook (`WM_KEYDOWN`); returns `true` if the event was handled. @endif
     */
    using KeyDownCallback = std::function<bool(WPARAM key, bool ctrl, bool shift)>;

    /**
     * @if LANG_RU @brief Уведомление об изменении размеров клиентской области консоли (`WM_SIZE`). @endif
     * @if LANG_EN @brief Notification invoked when the console client area is resized (`WM_SIZE`). @endif
     */
    using ResizeCallback = std::function<void()>;

    /**
     * @if LANG_RU @brief Уведомление о смене цветовой темы консоли. @endif
     * @if LANG_EN @brief Notification invoked when the console color theme changes. @endif
     */
    using ThemeChangedCallback = std::function<void(ConsoleThemeMode)>;

    /**
     * @if LANG_RU
     * @brief RAII-обёртка для автоматического закрытия сворачиваемого блока при выходе из области видимости.
     * @endif
     * @if LANG_EN
     * @brief RAII guard that automatically closes a collapsible block upon leaving scope.
     * @endif
     */
    class ScopedBlock {
    public:
        ScopedBlock(D2DConsole& console, std::wstring_view title,
            ConsoleColor color = ConsoleColor::Default, bool expanded = true,
            std::wstring_view payload = L"")
            : console_(&console) {
            console_->beginBlock(title, color, expanded, payload);
        }
        ~ScopedBlock() {
            if (console_) console_->endBlock();
        }
        ScopedBlock(const ScopedBlock&) = delete;
        ScopedBlock& operator=(const ScopedBlock&) = delete;
    private:
        D2DConsole* console_ = nullptr;
    };

    D2DConsole() = default;
    ~D2DConsole() { destroy(); }

    D2DConsole(const D2DConsole&) = delete;
    D2DConsole& operator=(const D2DConsole&) = delete;
    // =========================================================================
    // 1. Загрузка и сохранение настроек в .ini файл (привязка к каталогу .exe)
    // =========================================================================

    /**
     * @if LANG_RU
     * @brief Загружает настройки шрифта, темы, переноса строк и геометрии окна из `.ini`-файла.
     *
     * Если передано только имя файла без пути, оно автоматически привязывается к каталогу исполняемого `.exe`.
     * @param[in] iniFilePath Имя или полный путь к `.ini`-файлу конфигурации.
     * @endif
     * @if LANG_EN
     * @brief Loads font, theme, word-wrap, and window bounds settings from an `.ini` file.
     *
     * If only a filename without a directory is provided, it is resolved relative to the executable directory.
     * @param[in] iniFilePath Filename or full path to the `.ini` configuration file.
     * @endif
     */
    void loadSettings(const std::wstring& iniFilePath) {
        std::lock_guard lock(dataMutex_);
        if (iniFilePath.empty()) {
            iniPath_.clear();
            return;
        }

        if (iniFilePath.find(L'\\') == std::wstring::npos && iniFilePath.find(L'/') == std::wstring::npos) {
            wchar_t exePath[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exePath, MAX_PATH);
            std::wstring dir(exePath);
            size_t slash = dir.find_last_of(L"\\/");
            iniPath_ = (slash != std::wstring::npos) ? (dir.substr(0, slash + 1) + iniFilePath) : (L".\\" + iniFilePath);
        }
        else {
            iniPath_ = iniFilePath;
        }

        wchar_t fontBuf[LF_FACESIZE]{};
        GetPrivateProfileStringW(L"Font", L"Family", L"Consolas", fontBuf, LF_FACESIZE, iniPath_.c_str());
        fontFamily_ = fontBuf;

        int sizeInt = GetPrivateProfileIntW(L"Font", L"SizeDip", 15, iniPath_.c_str());
        fontSize_ = static_cast<float>(std::clamp(sizeInt, 8, 72));
        fontWeight_ = GetPrivateProfileIntW(L"Font", L"Bold", 0, iniPath_.c_str())
            ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
        fontStyle_ = GetPrivateProfileIntW(L"Font", L"Italic", 0, iniPath_.c_str())
            ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;

        int themeVal = GetPrivateProfileIntW(L"Appearance", L"Theme", 0, iniPath_.c_str());
        themeMode_ = (themeVal == 1) ? ConsoleThemeMode::Light : ConsoleThemeMode::Dark;
        showLineNumbers_ = GetPrivateProfileIntW(L"Appearance", L"LineNumbers", 0, iniPath_.c_str()) != 0;
        wordWrap_ = GetPrivateProfileIntW(L"Appearance", L"WordWrap", 0, iniPath_.c_str()) != 0;

        hasSavedBounds_ = GetPrivateProfileIntW(L"Window", L"HasBounds", 0, iniPath_.c_str()) != 0;
        if (hasSavedBounds_) {
            savedRect_.left = GetPrivateProfileIntW(L"Window", L"Left", CW_USEDEFAULT, iniPath_.c_str());
            savedRect_.top = GetPrivateProfileIntW(L"Window", L"Top", CW_USEDEFAULT, iniPath_.c_str());
            savedRect_.right = savedRect_.left + GetPrivateProfileIntW(L"Window", L"Width", 950, iniPath_.c_str());
            savedRect_.bottom = savedRect_.top + GetPrivateProfileIntW(L"Window", L"Height", 650, iniPath_.c_str());
            savedMaximized_ = GetPrivateProfileIntW(L"Window", L"Maximized", 0, iniPath_.c_str()) != 0;
        }
    }

    /**
     * @if LANG_RU
     * @brief Сохраняет текущие параметры отображения и координаты окна в `.ini`-файл.
     * @endif
     * @if LANG_EN
     * @brief Saves current appearance settings and window coordinates to the `.ini` file.
     * @endif
     */
    void saveSettings() const {
        HWND hwnd = hwnd_.load();
        std::lock_guard lock(dataMutex_);
        if (iniPath_.empty()) return;

        WritePrivateProfileStringW(L"Font", L"Family", fontFamily_.c_str(), iniPath_.c_str());
        WritePrivateProfileStringW(L"Font", L"SizeDip", std::to_wstring(static_cast<int>(fontSize_)).c_str(), iniPath_.c_str());
        WritePrivateProfileStringW(L"Font", L"Bold", (fontWeight_ >= DWRITE_FONT_WEIGHT_BOLD) ? L"1" : L"0", iniPath_.c_str());
        WritePrivateProfileStringW(L"Font", L"Italic", (fontStyle_ == DWRITE_FONT_STYLE_ITALIC) ? L"1" : L"0", iniPath_.c_str());
        WritePrivateProfileStringW(L"Appearance", L"Theme", (themeMode_ == ConsoleThemeMode::Light) ? L"1" : L"0", iniPath_.c_str());
        WritePrivateProfileStringW(L"Appearance", L"LineNumbers", showLineNumbers_ ? L"1" : L"0", iniPath_.c_str());
        WritePrivateProfileStringW(L"Appearance", L"WordWrap", wordWrap_ ? L"1" : L"0", iniPath_.c_str());

        if (hwnd && isStandaloneThread_) {
            WINDOWPLACEMENT wp{ sizeof(WINDOWPLACEMENT) };
            if (GetWindowPlacement(hwnd, &wp)) {
                RECT rc = wp.rcNormalPosition;
                WritePrivateProfileStringW(L"Window", L"HasBounds", L"1", iniPath_.c_str());
                WritePrivateProfileStringW(L"Window", L"Left", std::to_wstring(rc.left).c_str(), iniPath_.c_str());
                WritePrivateProfileStringW(L"Window", L"Top", std::to_wstring(rc.top).c_str(), iniPath_.c_str());
                WritePrivateProfileStringW(L"Window", L"Width", std::to_wstring(rc.right - rc.left).c_str(), iniPath_.c_str());
                WritePrivateProfileStringW(L"Window", L"Height", std::to_wstring(rc.bottom - rc.top).c_str(), iniPath_.c_str());
                WritePrivateProfileStringW(L"Window", L"Maximized", (wp.showCmd == SW_SHOWMAXIMIZED) ? L"1" : L"0", iniPath_.c_str());
            }
        }
    }

    /**
     * @if LANG_RU @brief Возвращает разрешённый путь к `.ini`-файлу настроек. @endif
     * @if LANG_EN @brief Returns the resolved path to the `.ini` settings file. @endif
     */
    const std::wstring& iniPath() const noexcept { return iniPath_; }

    /**
     * @if LANG_RU @brief Регистрирует обработчик двойного клика по гиперссылке. @endif
     * @if LANG_EN @brief Registers a callback for hyperlink double-clicks. @endif
     */
    void setOnLinkDoubleClick(LinkCallback cb) {
        std::lock_guard lock(dataMutex_);
        onLinkDoubleClick_ = std::move(cb);
    }

    /**
     * @if LANG_RU @brief Регистрирует перехватчик нажатий клавиш в окне консоли. @endif
     * @if LANG_EN @brief Registers a key-down interceptor for the console window. @endif
     */
    void setOnKeyDown(KeyDownCallback cb) {
        std::lock_guard lock(dataMutex_);
        onKeyDown_ = std::move(cb);
    }

    /**
     * @if LANG_RU @brief Регистрирует обработчик изменения размеров окна консоли. @endif
     * @if LANG_EN @brief Registers a resize callback for the console window. @endif
     */
    void setOnResize(ResizeCallback cb) {
        std::lock_guard lock(dataMutex_);
        onResize_ = std::move(cb);
    }

    /**
     * @if LANG_RU @brief Регистрирует обработчик смены цветовой темы консоли. @endif
     * @if LANG_EN @brief Registers a callback invoked when the console theme changes. @endif
     */
    void setOnThemeChanged(ThemeChangedCallback cb) {
        std::lock_guard lock(dataMutex_);
        onThemeChanged_ = std::move(cb);
    }

    /**
     * @if LANG_RU @brief Возвращает текущую активную цветовую тему консоли. @endif
     * @if LANG_EN @brief Returns the currently active console color theme. @endif
     */
    ConsoleThemeMode theme() const {
        std::lock_guard lock(dataMutex_);
        return themeMode_;
    }

    // =========================================================================
    // 2. Запуск в отдельном фоновом потоке
    // =========================================================================

    /**
     * @if LANG_RU
     * @brief Создаёт самостоятельное окно консоли в выделенном фоновом потоке со своим циклом сообщений.
     *
     * @param[in] title  Заголовок окна.
     * @param[in] width  Начальная ширина окна в пикселях (игнорируется при наличии сохранённой геометрии в `.ini`).
     * @param[in] height Начальная высота окна в пикселях.
     * @return `true`, если окно успешно создано; иначе `false`.
     * @endif
     * @if LANG_EN
     * @brief Creates a standalone console window on a dedicated background UI thread with its own message loop.
     *
     * @param[in] title  Window title text.
     * @param[in] width  Initial window width in pixels (overridden if bounds were saved in `.ini`).
     * @param[in] height Initial window height in pixels.
     * @return `true` if the window was created successfully; `false` otherwise.
     * @endif
     */
    bool createStandalone(const std::wstring& title = L"CircuitSolver Unicode Console",
        int width = 950, int height = 650) {
        if (hwnd_) return false;

        isStandaloneThread_ = true;
        std::atomic<bool> ready{ false };
        std::atomic<bool> success{ false };

        uiThread_ = std::thread([this, title, width, height, &ready, &success]() {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

            if (!registerWindowClass()) {
                ready = true;
                return;
            }

            int winX = CW_USEDEFAULT, winY = CW_USEDEFAULT;
            int winW = width, winH = height;
            bool maximize = false;

            {
                std::lock_guard lock(dataMutex_);
                if (hasSavedBounds_) {
                    if (MonitorFromRect(&savedRect_, MONITOR_DEFAULTTONULL) != nullptr) {
                        winX = savedRect_.left;
                        winY = savedRect_.top;
                        winW = std::max(250L, savedRect_.right - savedRect_.left);
                        winH = std::max(150L, savedRect_.bottom - savedRect_.top);
                        maximize = savedMaximized_;
                    }
                }
            }

            HWND hwnd = CreateWindowExW(
                0,
                kWindowClassName,
                title.c_str(),
                WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL,
                winX, winY, winW, winH,
                nullptr, nullptr, GetModuleHandleW(nullptr), this
            );

            if (!hwnd) {
                ready = true;
                CoUninitialize();
                return;
            }

            applyTitleBarTheme(hwnd);
            onPaint(hwnd);
            ShowWindow(hwnd, maximize ? SW_SHOWMAXIMIZED : SW_SHOW);
            UpdateWindow(hwnd);

            success = true;
            ready = true;

            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            CoUninitialize();
            });

        while (!ready.load()) {
            std::this_thread::yield();
        }
        return success.load();
    }

    // =========================================================================
    // 3. Создание как дочернего контрола (WS_CHILD)
    // =========================================================================

    /**
     * @if LANG_RU
     * @brief Создаёт консоль как дочерний элемент управления (`WS_CHILD`) внутри существующего родительского окна.
     *
     * @param[in] parentHwnd Дескриптор родительского окна.
     * @param[in] x          Координата X относительно клиентской области родителя.
     * @param[in] y          Координата Y относительно клиентской области родителя.
     * @param[in] width      Ширина элемента управления в пикселях.
     * @param[in] height     Высота элемента управления в пикселях.
     * @param[in] controlId  Идентификатор дочернего контрола.
     * @return Дескриптор созданного окна `HWND` или `nullptr` при ошибке.
     * @endif
     * @if LANG_EN
     * @brief Creates the console as a child control (`WS_CHILD`) embedded inside an existing parent window.
     *
     * @param[in] parentHwnd Parent window handle.
     * @param[in] x          X coordinate relative to the parent's client area.
     * @param[in] y          Y coordinate relative to the parent's client area.
     * @param[in] width      Control width in pixels.
     * @param[in] height     Control height in pixels.
     * @param[in] controlId  Child control identifier.
     * @return Handle `HWND` of the created window, or `nullptr` on failure.
     * @endif
     */
    HWND createChild(HWND parentHwnd, int x, int y, int width, int height, UINT controlId = 0) {
        if (hwnd_ || !parentHwnd) return nullptr;

        isStandaloneThread_ = false;
        if (!registerWindowClass()) return nullptr;

        HWND hwnd = CreateWindowExW(
            0,
            kWindowClassName,
            L"",
            WS_CHILD | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL,
            x, y, width, height,
            parentHwnd,
            reinterpret_cast<HMENU>(static_cast<uintptr_t>(controlId)),
            GetModuleHandleW(nullptr),
            this
        );

        if (hwnd) {
            onPaint(hwnd);
            ShowWindow(hwnd, SW_SHOW);
            UpdateWindow(hwnd);
        }
        return hwnd;
    }

    /**
     * @if LANG_RU @brief Закрывает окно консоли и дожидается завершения фонового UI-потока (если он был создан). @endif
     * @if LANG_EN @brief Closes the console window and joins the background UI thread (if running). @endif
     */
    void destroy() {
        HWND h = hwnd_.exchange(nullptr);
        if (h) {
            PostMessageW(h, WM_CLOSE, 0, 0);
        }
        if (uiThread_.joinable()) {
            uiThread_.join();
        }
    }

    /**
     * @if LANG_RU @brief Возвращает нативный дескриптор окна `HWND` консоли. @endif
     * @if LANG_EN @brief Returns the native Win32 window handle `HWND` of the console. @endif
     */
    HWND handle() const noexcept { return hwnd_.load(); }
    // =========================================================================
    // 4. Управление сворачиваемыми блоками (+/-)
    // =========================================================================

    /**
     * @if LANG_RU
     * @brief Открывает новый сворачиваемый иерархический блок (`+/-` в левом поле).
     *
     * @param[in] title       Заголовок блока.
     * @param[in] color       Цвет заголовка из перечисления ::ConsoleColor.
     * @param[in] expanded    Начальное состояние блока (`true` — развёрнут, `false` — свёрнут).
     * @param[in] linkPayload Необязательные метаданные, делающие заголовок кликабельной ссылкой.
     * @return Целочисленный идентификатор созданного блока.
     * @see endBlock(), scopedBlock()
     * @endif
     * @if LANG_EN
     * @brief Opens a new collapsible hierarchical block (`+/-` toggle in the left gutter).
     *
     * @param[in] title       Block header text.
     * @param[in] color       Header color from ::ConsoleColor.
     * @param[in] expanded    Initial expansion state (`true` = expanded, `false` = collapsed).
     * @param[in] linkPayload Optional metadata turning the header into a clickable link.
     * @return Integer identifier of the created block.
     * @see endBlock(), scopedBlock()
     * @endif
     */
    int beginBlock(std::wstring_view title, ConsoleColor color = ConsoleColor::Default,
        bool expanded = true, std::wstring_view linkPayload = L"") {
        int newId = 0;
        {
            std::lock_guard lock(dataMutex_);
            flushCurrentLineIfNeeded();

            int parentId = openBlockStack_.empty() ? -1 : openBlockStack_.back();
            int depth = static_cast<int>(openBlockStack_.size());

            BlockNode node;
            node.id = static_cast<int>(blocks_.size());
            node.parentId = parentId;
            node.depth = depth;
            node.isExpanded = expanded;
            node.header.segments.push_back(TextSegment{
                std::wstring(title),
                color,
                std::wstring(linkPayload)
                });

            newId = node.id;
            blocks_.push_back(node);

            LogEntry headerEntry;
            headerEntry.isBlockHeader = true;
            headerEntry.blockId = newId;
            headerEntry.parentBlockId = parentId;
            headerEntry.depth = depth;
            headerEntry.line = std::move(node.header);
            headerEntry.plainText = std::wstring(title);
            entries_.push_back(std::move(headerEntry));

            openBlockStack_.push_back(newId);
            layoutDirty_ = true;
        }
        requestRedraw(true);
        return newId;
    }

    /**
     * @if LANG_RU
     * @brief Закрывает текущий самый внутренний открытый сворачиваемый блок.
     * @endif
     * @if LANG_EN
     * @brief Closes the innermost currently open collapsible block.
     * @endif
     */
    void endBlock() {
        std::lock_guard lock(dataMutex_);
        flushCurrentLineIfNeeded();
        if (!openBlockStack_.empty()) {
            openBlockStack_.pop_back();
        }
    }

    /**
     * @if LANG_RU
     * @brief Создаёт RAII-объект ::ScopedBlock, автоматически закрывающий блок в деструкторе.
     * @endif
     * @if LANG_EN
     * @brief Creates a ::ScopedBlock RAII guard that automatically closes the block on destruction.
     * @endif
     */
    ScopedBlock scopedBlock(std::wstring_view title, ConsoleColor color = ConsoleColor::Default,
        bool expanded = true, std::wstring_view linkPayload = L"") {
        return ScopedBlock(*this, title, color, expanded, linkPayload);
    }

    /**
     * @if LANG_RU
     * @brief Программно разворачивает или сворачивает блок по его идентификатору.
     * @endif
     * @if LANG_EN
     * @brief Programmatically expands or collapses a block by its identifier.
     * @endif
     */
    void setBlockExpanded(int blockId, bool expanded) {
        {
            std::lock_guard lock(dataMutex_);
            if (blockId < 0 || blockId >= static_cast<int>(blocks_.size())) return;
            if (blocks_[blockId].isExpanded == expanded) return;
            blocks_[blockId].isExpanded = expanded;
            layoutDirty_ = true;
        }
        requestRedraw(false);
    }

    // =========================================================================
    // 5. Вывод текста, ссылок и настройки отображения
    // =========================================================================

    /**
     * @if LANG_RU @brief Выводит строку текста без автоматического перевода строки. @endif
     * @if LANG_EN @brief Appends text without a trailing newline. @endif
     */
    void print(std::wstring_view text, ConsoleColor color = ConsoleColor::Default) {
        appendSegmentInternal(text, color, L"");
    }

    /**
     * @if LANG_RU @brief Выводит строку текста с автоматическим переводом строки. @endif
     * @if LANG_EN @brief Appends text followed by a newline. @endif
     */
    void println(std::wstring_view text = L"", ConsoleColor color = ConsoleColor::Default) {
        std::wstring line(text);
        line.push_back(L'\n');
        appendSegmentInternal(line, color, L"");
    }

    /**
     * @if LANG_RU
     * @brief Выводит подчёркнутую кликабельную ссылку без перевода строки.
     * @param[in] text    Видимый текст ссылки.
     * @param[in] payload Скрытые данные, передаваемые в колбэк setOnLinkDoubleClick() при двойном клике.
     * @param[in] color   Цвет ссылки (по умолчанию ::ConsoleColor::Link).
     * @endif
     * @if LANG_EN
     * @brief Appends an underlined clickable hyperlink without a trailing newline.
     * @param[in] text    Visible link text.
     * @param[in] payload Hidden metadata passed to setOnLinkDoubleClick() on double-click.
     * @param[in] color   Link color (defaults to ::ConsoleColor::Link).
     * @endif
     */
    void printLink(std::wstring_view text, std::wstring_view payload,
        ConsoleColor color = ConsoleColor::Link) {
        appendSegmentInternal(text, color, payload);
    }

    /**
     * @if LANG_RU @brief Выводит подчёркнутую кликабельную ссылку с переводом строки. @endif
     * @if LANG_EN @brief Appends an underlined clickable hyperlink followed by a newline. @endif
     */
    void printlnLink(std::wstring_view text, std::wstring_view payload,
        ConsoleColor color = ConsoleColor::Link) {
        printLink(text, payload, color);
        print(L"\n", color);
    }

    /**
     * @if LANG_RU @brief Включает или отключает отображение колонки номеров логических строк. @endif
     * @if LANG_EN @brief Enables or disables the logical line numbers gutter column. @endif
     */
    void setShowLineNumbers(bool show) {
        {
            std::lock_guard lock(dataMutex_);
            if (showLineNumbers_ == show) return;
            showLineNumbers_ = show;
            layoutDirty_ = true;
        }
        saveSettings();
        requestRedraw(false);
    }

    /**
     * @if LANG_RU @brief Возвращает `true`, если включена нумерация строк. @endif
     * @if LANG_EN @brief Returns `true` if line numbers are enabled. @endif
     */
    bool showLineNumbers() const {
        std::lock_guard lock(dataMutex_);
        return showLineNumbers_;
    }

    /**
     * @if LANG_RU @brief Включает или отключает перенос длинных строк по ширине окна (Word Wrap). @endif
     * @if LANG_EN @brief Enables or disables soft word wrapping to the viewport width. @endif
     */
    void setWordWrap(bool wrap) {
        {
            std::lock_guard lock(dataMutex_);
            if (wordWrap_ == wrap) return;
            wordWrap_ = wrap;
            if (wordWrap_) scrollX_ = 0.0f;
            textFormat_.Reset();
            layoutDirty_ = true;
        }
        saveSettings();
        requestRedraw(false);
    }

    /**
     * @if LANG_RU @brief Возвращает `true`, если включён перенос длинных строк. @endif
     * @if LANG_EN @brief Returns `true` if word wrapping is enabled. @endif
     */
    bool wordWrap() const {
        std::lock_guard lock(dataMutex_);
        return wordWrap_;
    }

    // =========================================================================
    // 6. Zero-Copy доступ к строкам, подсветка и навигация для внешнего поиска
    // =========================================================================

    /**
     * @if LANG_RU @brief Возвращает общее количество логических записей (строк и заголовков блоков) в журнале. @endif
     * @if LANG_EN @brief Returns the total number of logical entries (lines and block headers) in the log. @endif
     */
    size_t entryCount() const {
        std::lock_guard lock(dataMutex_);
        return entries_.size();
    }

    /**
     * @if LANG_RU @brief Возвращает текстовое представление записи по индексу без копирования (`std::wstring_view`). @endif
     * @if LANG_EN @brief Returns a zero-copy `std::wstring_view` of the entry text at the given index. @endif
     */
    std::wstring_view entryText(size_t index) const {
        std::lock_guard lock(dataMutex_);
        if (index >= entries_.size()) return {};
        return entries_[index].plainText;
    }

    /**
     * @if LANG_RU
     * @brief Потокобезопасно обходит все логические записи журнала без копирования строк.
     * @param[in] fn Функтор вида `void(size_t index, std::wstring_view text, bool isBlockHeader)`
     *               или возвращающий `bool` (`false` прерывает обход).
     * @endif
     * @if LANG_EN
     * @brief Thread-safely iterates over all logical log entries without copying strings.
     * @param[in] fn Callable `void(size_t index, std::wstring_view text, bool isBlockHeader)`
     *               or returning `bool` (`false` stops iteration).
     * @endif
     */
    template <typename Fn>
    void forEachEntry(Fn&& fn) const {
        std::lock_guard lock(dataMutex_);
        for (size_t i = 0; i < entries_.size(); ++i) {
            if constexpr (std::is_invocable_r_v<bool, Fn, size_t, std::wstring_view, bool>) {
                if (!fn(i, std::wstring_view(entries_[i].plainText), entries_[i].isBlockHeader)) break;
            }
            else {
                fn(i, std::wstring_view(entries_[i].plainText), entries_[i].isBlockHeader);
            }
        }
    }

    /**
     * @if LANG_RU
     * @brief Предоставляет потокобезопасный Zero-Copy доступ к текущему развёрнутому видимому тексту.
     * @param[in] fn Функтор, принимающий `std::wstring_view`.
     * @endif
     * @if LANG_EN
     * @brief Provides thread-safe zero-copy access to the currently visible expanded text buffer.
     * @param[in] fn Callable accepting `std::wstring_view`.
     * @endif
     */
    template <typename Fn>
    void withVisibleBuffer(Fn&& fn) const {
        std::lock_guard lock(dataMutex_);
        fn(std::wstring_view(visibleBuffer_));
    }

    /**
     * @if LANG_RU @brief Возвращает полуинтервал `[outStart, outEnd)` текущего выделения текста в видимом буфере. @endif
     * @if LANG_EN @brief Returns the `[outStart, outEnd)` character range of the current selection in the visible buffer. @endif
     */
    void getSelectionRange(size_t& outStart, size_t& outEnd) const {
        std::lock_guard lock(dataMutex_);
        outStart = std::min(selAnchor_, selActive_);
        outEnd = std::max(selAnchor_, selActive_);
    }

    /**
     * @if LANG_RU
     * @brief Задаёт диапазоны подсветки совпадений поиска в видимом буфере.
     * @param[in] ranges      Вектор пар `(смещение, длина)` в символах `visibleBuffer_`.
     * @param[in] activeIndex Индекс текущего активного совпадения (подсвечивается ярче) или `size_t(-1)`.
     * @endif
     * @if LANG_EN
     * @brief Sets search match highlight ranges in the visible text buffer.
     * @param[in] ranges      Vector of `(offset, length)` character spans in `visibleBuffer_`.
     * @param[in] activeIndex Index of the currently focused match (highlighted brighter), or `size_t(-1)`.
     * @endif
     */
    void setSearchHighlights(std::vector<std::pair<size_t, size_t>> ranges,
        size_t activeIndex = static_cast<size_t>(-1)) {
            {
                std::lock_guard lock(dataMutex_);
                searchHighlights_ = std::move(ranges);
                activeHighlightIndex_ = activeIndex;
            }
            requestRedraw(false);
    }

    /**
     * @if LANG_RU @brief Снимает всю подсветку результатов поиска. @endif
     * @if LANG_EN @brief Clears all search highlight ranges. @endif
     */
    void clearSearchHighlights() {
        {
            std::lock_guard lock(dataMutex_);
            if (searchHighlights_.empty()) return;
            searchHighlights_.clear();
            activeHighlightIndex_ = static_cast<size_t>(-1);
        }
        requestRedraw(false);
    }

    /**
     * @if LANG_RU
     * @brief Прокручивает консоль к логической записи `index`, при необходимости разворачивая родительские блоки.
     * @endif
     * @if LANG_EN
     * @brief Scrolls the console to logical entry `index`, optionally expanding parent blocks.
     * @endif
     */
    bool scrollToEntry(size_t index, bool expandParents = true, bool selectLine = true) {
        HWND h = hwnd_.load();
        if (!h) return false;
        {
            std::lock_guard lock(dataMutex_);
            if (index >= entries_.size()) return false;
            if (expandParents) {
                int cur = entries_[index].isBlockHeader
                    ? blocks_[entries_[index].blockId].parentId
                    : entries_[index].parentBlockId;
                while (cur >= 0 && cur < static_cast<int>(blocks_.size())) {
                    blocks_[cur].isExpanded = true;
                    cur = blocks_[cur].parentId;
                }
            }
            pendingScrollEntry_ = index;
            pendingSelectEntry_ = selectLine;
            layoutDirty_ = true;
        }
        requestRedraw(false);
        return true;
    }

    /**
     * @if LANG_RU @brief Прокручивает консоль к заданному диапазону символов в видимом буфере. @endif
     * @if LANG_EN @brief Scrolls the console to the specified character range in the visible buffer. @endif
     */
    bool scrollToVisibleRange(size_t startChar, size_t length, bool selectMatch = true) {
        HWND h = hwnd_.load();
        if (!h) return false;
        {
            std::lock_guard lock(dataMutex_);
            size_t endChar = std::min(startChar + length, visibleBuffer_.size());
            startChar = std::min(startChar, endChar);
            if (selectMatch) {
                selAnchor_ = startChar;
                selActive_ = endChar;
            }
            pendingScrollChar_ = startChar;
        }
        requestRedraw(false);
        return true;
    }
    /**
     * @if LANG_RU @brief Полностью очищает содержимое журнала, блоки, выделение и подсветку поиска. @endif
     * @if LANG_EN @brief Completely clears the log entries, collapsible blocks, selection, and search highlights. @endif
     */
    void clear() {
        {
            std::lock_guard lock(dataMutex_);
            blocks_.clear();
            openBlockStack_.clear();
            entries_.clear();
            currentLine_.segments.clear();
            hasPendingLine_ = false;
            visibleBuffer_.clear();
            visibleColors_.clear();
            visibleLinks_.clear();
            visibleLines_.clear();
            searchHighlights_.clear();
            activeHighlightIndex_ = static_cast<size_t>(-1);
            selAnchor_ = 0;
            selActive_ = 0;
            scrollX_ = 0.0f;
            scrollY_ = 0.0f;
            autoScrollPaused_ = false;
            pendingScrollEntry_ = static_cast<size_t>(-1);
            pendingSelectEntry_ = false;
            pendingScrollChar_ = static_cast<size_t>(-1);
            layoutDirty_ = true;
        }
        requestRedraw(false);
    }

    /**
     * @if LANG_RU
     * @brief Устанавливает семейство, размер и начертание моноширинного шрифта DirectWrite и сохраняет в `.ini`.
     * @param[in] familyName Имя гарнитуры шрифта (например, `L"Consolas"`, `L"Cascadia Mono"`).
     * @param[in] sizeDip    Размер шрифта в аппаратно-независимых пикселях (DIP).
     * @param[in] weight     Насыщенность шрифта (`DWRITE_FONT_WEIGHT`).
     * @param[in] style      Наклон шрифта (`DWRITE_FONT_STYLE`).
     * @endif
     * @if LANG_EN
     * @brief Sets the DirectWrite font family, size, and style, and persists them to the `.ini` file.
     * @param[in] familyName Font family name (e.g., `L"Consolas"`, `L"Cascadia Mono"`).
     * @param[in] sizeDip    Font size in device-independent pixels (DIPs).
     * @param[in] weight     Font weight (`DWRITE_FONT_WEIGHT`).
     * @param[in] style      Font style (`DWRITE_FONT_STYLE`).
     * @endif
     */
    void setFont(const std::wstring& familyName, float sizeDip = 15.0f,
        DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL) {
            {
                std::lock_guard lock(dataMutex_);
                fontFamily_ = familyName;
                fontSize_ = sizeDip;
                fontWeight_ = weight;
                fontStyle_ = style;
                textFormat_.Reset();
                lineNumFormat_.Reset();
                layoutDirty_ = true;
            }
            saveSettings();
            requestRedraw(false);
    }

    /**
     * @if LANG_RU
     * @brief Переключает цветовую тему консоли (`Dark` / `Light`), обновляет заголовок окна DWM и уведомляет подписчиков.
     * @endif
     * @if LANG_EN
     * @brief Switches the console color theme (`Dark` / `Light`), updates DWM title bar styling, and notifies listeners.
     * @endif
     */
    void setTheme(ConsoleThemeMode mode) {
        {
            std::lock_guard lock(dataMutex_);
            themeMode_ = mode;
            discardDeviceResources();
        }
        HWND h = hwnd_.load();
        if (h && isStandaloneThread_) {
            applyTitleBarTheme(h);
        }
        saveSettings();
        requestRedraw(false);

        ThemeChangedCallback themeCb;
        {
            std::lock_guard lock(dataMutex_);
            themeCb = onThemeChanged_;
        }
        if (themeCb) themeCb(mode);
    }

    /**
     * @if LANG_RU @brief Блокирует вызывающий поток до закрытия самостоятельного окна консоли пользователем. @endif
     * @if LANG_EN @brief Blocks the calling thread until the standalone console window is closed by the user. @endif
     */
    void waitForClose() {
        if (uiThread_.joinable()) {
            uiThread_.join();
        }
    }

private:
    static constexpr wchar_t kWindowClassName[] = L"D2DUnicodeConsoleClass";

    enum MenuId : UINT {
        IDM_COPY = 1001,
        IDM_SELECT_ALL = 1002,
        IDM_CLEAR = 1003,
        IDM_FONT = 1004,
        IDM_EXPAND_ALL = 1005,
        IDM_COLLAPSE_ALL = 1006,
        IDM_THEME_DARK = 1007,
        IDM_THEME_LIGHT = 1008,
        IDM_LINE_NUMBERS = 1009,
        IDM_WORD_WRAP = 1010
    };

    static constexpr UINT WM_APP_UPDATE_TEXT = WM_APP + 1;

    struct TextSegment {
        std::wstring text;
        ConsoleColor color = ConsoleColor::Default;
        std::wstring linkPayload;
    };

    struct LogLine {
        std::vector<TextSegment> segments;
    };

    struct BlockNode {
        int id = -1;
        int parentId = -1;
        int depth = 0;
        bool isExpanded = true;
        LogLine header;
    };

    struct LogEntry {
        bool isBlockHeader = false;
        int blockId = -1;
        int parentBlockId = -1;
        int depth = 0;
        LogLine line;
        std::wstring plainText;
    };

    struct ColorSpan {
        UINT32 start = 0;
        UINT32 length = 0;
        ConsoleColor color = ConsoleColor::Default;
    };

    struct LinkSpan {
        UINT32 start = 0;
        UINT32 length = 0;
        std::wstring payload;
        std::wstring text;
    };

    struct VisibleLineInfo {
        size_t entryIndex = static_cast<size_t>(-1);
        size_t logicalLineNumber = 0;
        UINT32 startChar = 0;
        UINT32 endChar = 0;
        bool isBlockHeader = false;
        int blockId = -1;
        bool isExpanded = true;
        int depth = 0;
    };

    struct Palette {
        D2D1_COLOR_F background;
        D2D1_COLOR_F gutterBg;
        D2D1_COLOR_F gutterGlyph;
        D2D1_COLOR_F selection;
        D2D1_COLOR_F colors[7];
    };

    static Palette getPalette(ConsoleThemeMode mode) {
        if (mode == ConsoleThemeMode::Light) {
            return Palette{
                D2D1::ColorF(0.98f, 0.98f, 0.99f, 1.0f),
                D2D1::ColorF(0.93f, 0.94f, 0.96f, 1.0f),
                D2D1::ColorF(0.35f, 0.40f, 0.48f, 1.0f),
                D2D1::ColorF(0.20f, 0.50f, 0.90f, 0.30f),
                {
                    D2D1::ColorF(0.10f, 0.12f, 0.15f, 1.0f),
                    D2D1::ColorF(0.05f, 0.42f, 0.72f, 1.0f),
                    D2D1::ColorF(0.72f, 0.45f, 0.00f, 1.0f),
                    D2D1::ColorF(0.80f, 0.12f, 0.12f, 1.0f),
                    D2D1::ColorF(0.10f, 0.55f, 0.22f, 1.0f),
                    D2D1::ColorF(0.48f, 0.52f, 0.58f, 1.0f),
                    D2D1::ColorF(0.04f, 0.36f, 0.78f, 1.0f)
                }
            };
        }
        return Palette{
            D2D1::ColorF(0.08f, 0.09f, 0.11f, 1.0f),
            D2D1::ColorF(0.11f, 0.12f, 0.15f, 1.0f),
            D2D1::ColorF(0.65f, 0.70f, 0.78f, 1.0f),
            D2D1::ColorF(0.22f, 0.48f, 0.85f, 0.45f),
            {
                D2D1::ColorF(0.90f, 0.92f, 0.95f, 1.0f),
                D2D1::ColorF(0.38f, 0.75f, 0.98f, 1.0f),
                D2D1::ColorF(0.96f, 0.76f, 0.26f, 1.0f),
                D2D1::ColorF(0.96f, 0.36f, 0.36f, 1.0f),
                D2D1::ColorF(0.35f, 0.85f, 0.48f, 1.0f),
                D2D1::ColorF(0.55f, 0.58f, 0.65f, 1.0f),
                D2D1::ColorF(0.42f, 0.72f, 1.00f, 1.0f)
            }
        };
    }
    std::atomic<HWND> hwnd_{ nullptr };
    std::thread uiThread_;
    bool isStandaloneThread_ = false;

    mutable std::recursive_mutex dataMutex_;
    std::wstring iniPath_;
    bool hasSavedBounds_ = false;
    RECT savedRect_{};
    bool savedMaximized_ = false;

    LinkCallback onLinkDoubleClick_;
    KeyDownCallback onKeyDown_;
    ResizeCallback onResize_;
    ThemeChangedCallback onThemeChanged_;

    std::vector<BlockNode> blocks_;
    std::vector<int> openBlockStack_;
    std::vector<LogEntry> entries_;
    LogLine currentLine_;
    bool hasPendingLine_ = false;

    std::wstring visibleBuffer_;
    std::vector<ColorSpan> visibleColors_;
    std::vector<LinkSpan> visibleLinks_;
    std::vector<VisibleLineInfo> visibleLines_;

    std::vector<std::pair<size_t, size_t>> searchHighlights_;
    size_t activeHighlightIndex_ = static_cast<size_t>(-1);

    size_t selAnchor_ = 0;
    size_t selActive_ = 0;
    bool isSelecting_ = false;
    bool layoutDirty_ = true;

    std::wstring fontFamily_ = L"Consolas";
    float fontSize_ = 15.0f;
    DWRITE_FONT_WEIGHT fontWeight_ = DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE fontStyle_ = DWRITE_FONT_STYLE_NORMAL;
    ConsoleThemeMode themeMode_ = ConsoleThemeMode::Dark;
    bool showLineNumbers_ = false;
    bool wordWrap_ = false;
    size_t pendingScrollEntry_ = static_cast<size_t>(-1);
    bool pendingSelectEntry_ = false;
    size_t pendingScrollChar_ = static_cast<size_t>(-1);

    float scrollX_ = 0.0f;
    float scrollY_ = 0.0f;
    float contentWidth_ = 0.0f;
    float contentHeight_ = 0.0f;
    bool autoScrollPaused_ = false;
    bool hasCaret_ = false;

    const float foldStripWidth_ = 24.0f;
    float lineNumStripWidth_ = 0.0f;
    const float padding_ = 10.0f;

    float totalGutterWidth() const noexcept {
        return lineNumStripWidth_ + foldStripWidth_;
    }

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> gutterBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> gutterGlyphBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> selectionBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> highlightBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> activeHighlightBrush_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> colorBrushes_[7];

    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> lineNumFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> textLayout_;

    void appendSegmentInternal(std::wstring_view text, ConsoleColor color, std::wstring_view payload) {
        if (text.empty()) return;
        {
            std::lock_guard lock(dataMutex_);
            size_t pos = 0;
            while (pos < text.size()) {
                size_t nl = text.find(L'\n', pos);
                std::wstring_view chunk = (nl == std::wstring_view::npos)
                    ? text.substr(pos)
                    : text.substr(pos, nl - pos);
                if (!chunk.empty() && chunk.back() == L'\r') {
                    chunk.remove_suffix(1);
                }
                if (!chunk.empty()) {
                    currentLine_.segments.push_back(TextSegment{
                        std::wstring(chunk), color, std::wstring(payload)
                        });
                    hasPendingLine_ = true;
                }
                if (nl != std::wstring_view::npos) {
                    commitCurrentLine();
                    pos = nl + 1;
                }
                else {
                    break;
                }
            }
            layoutDirty_ = true;
        }
        requestRedraw(true);
    }

    void flushCurrentLineIfNeeded() {
        if (hasPendingLine_) {
            commitCurrentLine();
        }
    }

    void commitCurrentLine() {
        LogEntry entry;
        entry.isBlockHeader = false;
        entry.parentBlockId = openBlockStack_.empty() ? -1 : openBlockStack_.back();
        entry.depth = static_cast<int>(openBlockStack_.size());
        entry.line = std::move(currentLine_);
        for (const auto& seg : entry.line.segments) {
            entry.plainText.append(seg.text);
        }
        entries_.push_back(std::move(entry));

        currentLine_.segments.clear();
        hasPendingLine_ = false;
    }

    bool isBlockVisible(int blockId) const {
        int cur = blockId;
        while (cur >= 0 && cur < static_cast<int>(blocks_.size())) {
            int parent = blocks_[cur].parentId;
            if (parent >= 0 && !blocks_[parent].isExpanded) {
                return false;
            }
            cur = parent;
        }
        return true;
    }

    size_t countHiddenLinesInBlock(int blockId) const {
        size_t count = 0;
        for (const auto& e : entries_) {
            int cur = e.isBlockHeader ? blocks_[e.blockId].parentId : e.parentBlockId;
            while (cur >= 0) {
                if (cur == blockId) {
                    ++count;
                    break;
                }
                cur = blocks_[cur].parentId;
            }
        }
        return count;
    }

    static bool registerWindowClass() {
        static bool registered = []() {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(WNDCLASSEXW);
            wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
            wc.lpfnWndProc = &D2DConsole::StaticWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
            wc.lpszClassName = kWindowClassName;
            return RegisterClassExW(&wc) != 0;
            }();
            return registered;
    }

    void applyTitleBarTheme(HWND hwnd) {
        BOOL useDark = (themeMode_ == ConsoleThemeMode::Dark) ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark));

        SendMessageW(hwnd, WM_NCACTIVATE, FALSE, 0);
        SendMessageW(hwnd, WM_NCACTIVATE, TRUE, 0);
        DwmFlush();

        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    }

    void requestRedraw(bool isNewTextAppended) {
        HWND h = hwnd_.load();
        if (h) {
            PostMessageW(h, WM_APP_UPDATE_TEXT, isNewTextAppended ? 1 : 0, 0);
        }
    }

    bool createDeviceIndependentResources() {
        if (!d2dFactory_) {
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) {
                return false;
            }
        }
        if (!dwriteFactory_) {
            if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
                return false;
            }
        }
        return true;
    }

    bool createDeviceResources(HWND hwnd) {
        if (renderTarget_) return true;
        if (!createDeviceIndependentResources()) return false;

        RECT rc{};
        GetClientRect(hwnd, &rc);
        D2D1_SIZE_U size = D2D1::SizeU(
            static_cast<UINT32>(std::max(1L, rc.right - rc.left)),
            static_cast<UINT32>(std::max(1L, rc.bottom - rc.top))
        );

        HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(),
            D2D1::HwndRenderTargetProperties(hwnd, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY),
            renderTarget_.GetAddressOf()
        );
        if (FAILED(hr)) return false;

        renderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);

        Palette pal = getPalette(themeMode_);
        renderTarget_->CreateSolidColorBrush(pal.gutterBg, gutterBrush_.GetAddressOf());
        renderTarget_->CreateSolidColorBrush(pal.gutterGlyph, gutterGlyphBrush_.GetAddressOf());
        renderTarget_->CreateSolidColorBrush(pal.selection, selectionBrush_.GetAddressOf());
        renderTarget_->CreateSolidColorBrush(
            D2D1::ColorF(0.95f, 0.72f, 0.15f, 0.28f), highlightBrush_.GetAddressOf());
        renderTarget_->CreateSolidColorBrush(
            D2D1::ColorF(0.98f, 0.55f, 0.08f, 0.55f), activeHighlightBrush_.GetAddressOf());
        for (int i = 0; i < 7; ++i) {
            renderTarget_->CreateSolidColorBrush(pal.colors[i], colorBrushes_[i].GetAddressOf());
        }
        return true;
    }

    void discardDeviceResources() {
        renderTarget_.Reset();
        gutterBrush_.Reset();
        gutterGlyphBrush_.Reset();
        selectionBrush_.Reset();
        highlightBrush_.Reset();
        activeHighlightBrush_.Reset();
        for (auto& b : colorBrushes_) b.Reset();
    }

    void rebuildTextLayout(HWND hwnd) {
        std::lock_guard lock(dataMutex_);
        if (!layoutDirty_ &&
            pendingScrollEntry_ == static_cast<size_t>(-1) &&
            pendingScrollChar_ == static_cast<size_t>(-1) &&
            textLayout_) {
            return;
        }
        if (!createDeviceIndependentResources()) return;

        if (!textFormat_) {
            HRESULT hr = dwriteFactory_->CreateTextFormat(
                fontFamily_.c_str(),
                nullptr,
                fontWeight_,
                fontStyle_,
                DWRITE_FONT_STRETCH_NORMAL,
                fontSize_,
                L"",
                textFormat_.GetAddressOf()
            );
            if (FAILED(hr)) return;
            textFormat_->SetWordWrapping(wordWrap_ ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        }

        if (!lineNumFormat_) {
            HRESULT hr = dwriteFactory_->CreateTextFormat(
                fontFamily_.c_str(),
                nullptr,
                DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                std::max(10.0f, fontSize_ * 0.9f),
                L"",
                lineNumFormat_.GetAddressOf()
            );
            if (SUCCEEDED(hr) && lineNumFormat_) {
                lineNumFormat_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                lineNumFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }
        size_t totalLogicalLines = entries_.size() + (hasPendingLine_ ? 1 : 0);
        if (showLineNumbers_) {
            size_t digits = std::to_string(std::max<size_t>(100, totalLogicalLines)).size();
            lineNumStripWidth_ = static_cast<float>(digits) * (fontSize_ * 0.62f) + 14.0f;
        }
        else {
            lineNumStripWidth_ = 0.0f;
        }

        visibleBuffer_.clear();
        visibleColors_.clear();
        visibleLinks_.clear();
        visibleLines_.clear();

        auto appendEntryToVisible = [&](const LogEntry& entry, size_t entryIdx, size_t logicalNum, bool addNewline) {
            if (entry.isBlockHeader) {
                if (!isBlockVisible(entry.blockId)) return;
            }
            else {
                if (entry.parentBlockId >= 0 &&
                    (!blocks_[entry.parentBlockId].isExpanded || !isBlockVisible(entry.parentBlockId))) {
                    return;
                }
            }

            VisibleLineInfo lineInfo;
            lineInfo.entryIndex = entryIdx;
            lineInfo.logicalLineNumber = logicalNum;
            lineInfo.startChar = static_cast<UINT32>(visibleBuffer_.size());
            lineInfo.isBlockHeader = entry.isBlockHeader;
            lineInfo.blockId = entry.blockId;
            lineInfo.depth = entry.depth;
            lineInfo.isExpanded = entry.isBlockHeader ? blocks_[entry.blockId].isExpanded : true;

            if (entry.depth > 0) {
                visibleBuffer_.append(static_cast<size_t>(entry.depth) * 2, L' ');
            }

            for (const auto& seg : entry.line.segments) {
                UINT32 segStart = static_cast<UINT32>(visibleBuffer_.size());
                visibleBuffer_.append(seg.text);
                UINT32 segLen = static_cast<UINT32>(seg.text.size());

                if (segLen > 0) {
                    visibleColors_.push_back(ColorSpan{ segStart, segLen, seg.color });
                    if (!seg.linkPayload.empty()) {
                        visibleLinks_.push_back(LinkSpan{ segStart, segLen, seg.linkPayload, seg.text });
                    }
                }
            }

            if (entry.isBlockHeader && !lineInfo.isExpanded) {
                size_t hidden = countHiddenLinesInBlock(entry.blockId);
                std::wstring badge = L"  ... [" + std::to_wstring(hidden) + L"]";
                UINT32 badgeStart = static_cast<UINT32>(visibleBuffer_.size());
                visibleBuffer_.append(badge);
                visibleColors_.push_back(ColorSpan{
                    badgeStart, static_cast<UINT32>(badge.size()), ConsoleColor::Muted
                    });
            }

            lineInfo.endChar = static_cast<UINT32>(visibleBuffer_.size());
            if (addNewline) {
                visibleBuffer_.push_back(L'\n');
            }
            visibleLines_.push_back(lineInfo);
            };

        for (size_t i = 0; i < entries_.size(); ++i) {
            appendEntryToVisible(entries_[i], i, i + 1, true);
        }
        if (hasPendingLine_) {
            LogEntry pending;
            pending.isBlockHeader = false;
            pending.parentBlockId = openBlockStack_.empty() ? -1 : openBlockStack_.back();
            pending.depth = static_cast<int>(openBlockStack_.size());
            pending.line = currentLine_;
            appendEntryToVisible(pending, static_cast<size_t>(-1), entries_.size() + 1, false);
        }

        selAnchor_ = std::min(selAnchor_, visibleBuffer_.size());
        selActive_ = std::min(selActive_, visibleBuffer_.size());

        float gutterW = totalGutterWidth();
        RECT clientRc{};
        GetClientRect(hwnd, &clientRc);
        float viewW = static_cast<float>(std::max(1L, clientRc.right - clientRc.left));
        float viewH = static_cast<float>(std::max(1L, clientRc.bottom - clientRc.top));
        float layoutMaxW = wordWrap_
            ? std::max(80.0f, viewW - gutterW - padding_ * 2.0f)
            : 100000.0f;

        textLayout_.Reset();
        HRESULT hr = dwriteFactory_->CreateTextLayout(
            visibleBuffer_.c_str(),
            static_cast<UINT32>(visibleBuffer_.size()),
            textFormat_.Get(),
            layoutMaxW,
            100000.0f,
            textLayout_.GetAddressOf()
        );

        if (SUCCEEDED(hr) && textLayout_) {
            for (const auto& link : visibleLinks_) {
                textLayout_->SetUnderline(TRUE, DWRITE_TEXT_RANGE{ link.start, link.length });
            }

            DWRITE_TEXT_METRICS metrics{};
            textLayout_->GetMetrics(&metrics);
            contentWidth_ = wordWrap_
                ? viewW
                : (metrics.widthIncludingTrailingWhitespace + gutterW + padding_ * 2.0f);
            contentHeight_ = metrics.height + padding_ * 2.0f;
        }
        else {
            contentWidth_ = gutterW + padding_ * 2.0f;
            contentHeight_ = padding_ * 2.0f;
        }

        if (pendingScrollEntry_ != static_cast<size_t>(-1) && textLayout_) {
            for (const auto& vl : visibleLines_) {
                if (vl.entryIndex == pendingScrollEntry_) {
                    if (pendingSelectEntry_) {
                        selAnchor_ = vl.startChar;
                        selActive_ = vl.endChar;
                    }
                    float lx = 0.0f, ly = 0.0f;
                    DWRITE_HIT_TEST_METRICS hm{};
                    if (SUCCEEDED(textLayout_->HitTestTextPosition(vl.startChar, FALSE, &lx, &ly, &hm))) {
                        scrollY_ = std::max(0.0f, ly + padding_ - viewH * 0.35f);
                        autoScrollPaused_ = true;
                    }
                    break;
                }
            }
            pendingScrollEntry_ = static_cast<size_t>(-1);
            pendingSelectEntry_ = false;
        }

        if (pendingScrollChar_ != static_cast<size_t>(-1) && textLayout_) {
            size_t targetPos = std::min(pendingScrollChar_, visibleBuffer_.size());
            float lx = 0.0f, ly = 0.0f;
            DWRITE_HIT_TEST_METRICS hm{};
            if (SUCCEEDED(textLayout_->HitTestTextPosition(static_cast<UINT32>(targetPos), FALSE, &lx, &ly, &hm))) {
                scrollY_ = std::max(0.0f, ly + padding_ - viewH * 0.35f);
                if (!wordWrap_) {
                    float textAreaW = std::max(80.0f, viewW - gutterW - padding_ * 2.0f);
                    scrollX_ = std::max(0.0f, lx - textAreaW * 0.35f);
                }
                autoScrollPaused_ = true;
            }
            pendingScrollChar_ = static_cast<size_t>(-1);
        }

        layoutDirty_ = false;
        updateScrollBars(hwnd);
    }

    void updateScrollBars(HWND hwnd) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        float viewW = static_cast<float>(std::max(1L, rc.right - rc.left));
        float viewH = static_cast<float>(std::max(1L, rc.bottom - rc.top));

        float maxScrollX = std::max(0.0f, contentWidth_ - viewW);
        float maxScrollY = std::max(0.0f, contentHeight_ - viewH);
        scrollX_ = std::clamp(scrollX_, 0.0f, maxScrollX);
        scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY);

        SCROLLINFO siV{ sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE | SIF_POS, 0,
                       static_cast<int>(contentHeight_), static_cast<UINT>(viewH), static_cast<int>(scrollY_), 0 };
        SetScrollInfo(hwnd, SB_VERT, &siV, TRUE);

        SCROLLINFO siH{ sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE | SIF_POS, 0,
                       static_cast<int>(contentWidth_), static_cast<UINT>(viewW), static_cast<int>(scrollX_), 0 };
        SetScrollInfo(hwnd, SB_HORZ, &siH, TRUE);

        updateCaretPosition(hwnd);
    }

    size_t hitTestMouse(int mouseX, int mouseY, bool* outIsInsideText = nullptr) {
        if (outIsInsideText) *outIsInsideText = false;
        if (!textLayout_) return 0;

        float textX = static_cast<float>(mouseX) + scrollX_ - (totalGutterWidth() + padding_);
        float textY = static_cast<float>(mouseY) + scrollY_ - padding_;

        BOOL isTrailingHit = FALSE;
        BOOL isInside = FALSE;
        DWRITE_HIT_TEST_METRICS metrics{};

        if (SUCCEEDED(textLayout_->HitTestPoint(textX, textY, &isTrailingHit, &isInside, &metrics))) {
            if (outIsInsideText) *outIsInsideText = (isInside != FALSE);
            size_t pos = metrics.textPosition + (isTrailingHit ? metrics.length : 0);
            std::lock_guard lock(dataMutex_);
            return std::min(pos, visibleBuffer_.size());
        }
        return 0;
    }

    void updateCaretPosition(HWND hwnd) {
        if (!hasCaret_ || !textLayout_) return;
        size_t activePos = 0;
        {
            std::lock_guard lock(dataMutex_);
            activePos = std::min(selActive_, visibleBuffer_.size());
        }
        float caretX = 0.0f, caretY = 0.0f;
        DWRITE_HIT_TEST_METRICS metrics{};
        if (SUCCEEDED(textLayout_->HitTestTextPosition(
            static_cast<UINT32>(activePos), FALSE, &caretX, &caretY, &metrics))) {
            int screenX = static_cast<int>(caretX - scrollX_ + totalGutterWidth() + padding_);
            int screenY = static_cast<int>(caretY - scrollY_ + padding_);
            SetCaretPos(screenX, screenY);
        }
    }

    void onPaint(HWND hwnd) {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);

        if (!createDeviceResources(hwnd)) {
            EndPaint(hwnd, &ps);
            return;
        }

        rebuildTextLayout(hwnd);

        RECT rc{};
        GetClientRect(hwnd, &rc);
        float viewH = static_cast<float>(rc.bottom - rc.top);

        Palette pal = getPalette(themeMode_);
        renderTarget_->BeginDraw();
        renderTarget_->Clear(pal.background);

        float gutterW = totalGutterWidth();
        float textOriginX = gutterW + padding_ - scrollX_;
        float textOriginY = padding_ - scrollY_;

        renderTarget_->SetTransform(D2D1::Matrix3x2F::Translation(textOriginX, textOriginY));

        std::lock_guard lock(dataMutex_);

        if (textLayout_) {
            for (const auto& span : visibleColors_) {
                int idx = static_cast<int>(span.color);
                if (idx >= 0 && idx < 7 && colorBrushes_[idx]) {
                    textLayout_->SetDrawingEffect(
                        colorBrushes_[idx].Get(),
                        DWRITE_TEXT_RANGE{ span.start, span.length }
                    );
                }
            }
        }

        if (textLayout_ && !searchHighlights_.empty() && highlightBrush_ && activeHighlightBrush_) {
            for (size_t hi = 0; hi < searchHighlights_.size(); ++hi) {
                size_t hStart = std::min(searchHighlights_[hi].first, visibleBuffer_.size());
                size_t hLen = std::min(searchHighlights_[hi].second, visibleBuffer_.size() - hStart);
                if (hLen == 0) continue;

                UINT32 count = 0;
                textLayout_->HitTestTextRange(static_cast<UINT32>(hStart), static_cast<UINT32>(hLen), 0, 0, nullptr, 0, &count);
                if (count > 0) {
                    std::vector<DWRITE_HIT_TEST_METRICS> hits(count);
                    if (SUCCEEDED(textLayout_->HitTestTextRange(
                        static_cast<UINT32>(hStart), static_cast<UINT32>(hLen), 0, 0, hits.data(), count, &count))) {
                        ID2D1SolidColorBrush* br = (hi == activeHighlightIndex_)
                            ? activeHighlightBrush_.Get()
                            : highlightBrush_.Get();
                        for (const auto& m : hits) {
                            renderTarget_->FillRectangle(
                                D2D1::RectF(m.left, m.top, m.left + std::max(m.width, 3.0f), m.top + m.height),
                                br
                            );
                        }
                    }
                }
            }
        }

        size_t a = std::min(selAnchor_, visibleBuffer_.size());
        size_t b = std::min(selActive_, visibleBuffer_.size());
        size_t selStart = std::min(a, b);
        size_t selLen = std::max(a, b) - selStart;

        if (textLayout_ && selLen > 0) {
            UINT32 count = 0;
            textLayout_->HitTestTextRange(static_cast<UINT32>(selStart), static_cast<UINT32>(selLen), 0, 0, nullptr, 0, &count);
            if (count > 0) {
                std::vector<DWRITE_HIT_TEST_METRICS> hits(count);
                if (SUCCEEDED(textLayout_->HitTestTextRange(
                    static_cast<UINT32>(selStart), static_cast<UINT32>(selLen), 0, 0, hits.data(), count, &count))) {
                    for (const auto& m : hits) {
                        renderTarget_->FillRectangle(
                            D2D1::RectF(m.left, m.top, m.left + std::max(m.width, 4.0f), m.top + m.height),
                            selectionBrush_.Get()
                        );
                    }
                }
            }
        }

        if (textLayout_) {
            renderTarget_->DrawTextLayout(
                D2D1::Point2F(0.0f, 0.0f),
                textLayout_.Get(),
                colorBrushes_[0].Get(),
                D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT
            );
        }
        renderTarget_->SetTransform(D2D1::Matrix3x2F::Identity());
        renderTarget_->FillRectangle(D2D1::RectF(0.0f, 0.0f, gutterW, viewH), gutterBrush_.Get());

        if (textLayout_) {
            for (const auto& line : visibleLines_) {
                float lx = 0.0f, ly = 0.0f;
                DWRITE_HIT_TEST_METRICS hm{};
                if (!SUCCEEDED(textLayout_->HitTestTextPosition(line.startChar, FALSE, &lx, &ly, &hm))) {
                    continue;
                }

                float topY = ly + textOriginY;
                if (topY + hm.height < 0.0f || topY > viewH) continue;

                if (showLineNumbers_ && lineNumFormat_ && lineNumStripWidth_ > 4.0f) {
                    std::wstring numStr = std::to_wstring(line.logicalLineNumber);
                    D2D1_RECT_F numRect = D2D1::RectF(
                        4.0f,
                        topY,
                        lineNumStripWidth_ - 4.0f,
                        topY + hm.height
                    );
                    renderTarget_->DrawTextW(
                        numStr.c_str(),
                        static_cast<UINT32>(numStr.size()),
                        lineNumFormat_.Get(),
                        numRect,
                        colorBrushes_[static_cast<int>(ConsoleColor::Muted)].Get()
                    );
                }

                if (line.isBlockHeader) {
                    float boxSize = 11.0f;
                    float bx = lineNumStripWidth_ + (foldStripWidth_ - boxSize) * 0.5f;
                    float by = topY + (hm.height - boxSize) * 0.5f;

                    D2D1_RECT_F box = D2D1::RectF(bx, by, bx + boxSize, by + boxSize);
                    renderTarget_->DrawRectangle(box, gutterGlyphBrush_.Get(), 1.0f);

                    float midY = by + boxSize * 0.5f;
                    renderTarget_->DrawLine(
                        D2D1::Point2F(bx + 2.5f, midY),
                        D2D1::Point2F(bx + boxSize - 2.5f, midY),
                        gutterGlyphBrush_.Get(), 1.2f
                    );

                    if (!line.isExpanded) {
                        float midX = bx + boxSize * 0.5f;
                        renderTarget_->DrawLine(
                            D2D1::Point2F(midX, by + 2.5f),
                            D2D1::Point2F(midX, by + boxSize - 2.5f),
                            gutterGlyphBrush_.Get(), 1.2f
                        );
                    }
                }
            }
        }

        if (renderTarget_->EndDraw() == D2DERR_RECREATE_TARGET) {
            discardDeviceResources();
        }
        EndPaint(hwnd, &ps);
    }

    int hitTestGutterBlock(int mouseX, int mouseY) {
        int foldStartX = static_cast<int>(lineNumStripWidth_);
        int foldEndX = static_cast<int>(totalGutterWidth());
        if (mouseX < foldStartX || mouseX > foldEndX || !textLayout_) return -1;

        float textOriginY = padding_ - scrollY_;

        std::lock_guard lock(dataMutex_);
        for (const auto& line : visibleLines_) {
            if (!line.isBlockHeader) continue;
            float lx = 0.0f, ly = 0.0f;
            DWRITE_HIT_TEST_METRICS hm{};
            if (SUCCEEDED(textLayout_->HitTestTextPosition(line.startChar, FALSE, &lx, &ly, &hm))) {
                float top = ly + textOriginY;
                float bottom = top + hm.height;
                if (mouseY >= static_cast<int>(top) && mouseY <= static_cast<int>(bottom)) {
                    return line.blockId;
                }
            }
        }
        return -1;
    }

    bool findLinkAtPosition(size_t pos, std::wstring& outPayload, std::wstring& outText) const {
        std::lock_guard lock(dataMutex_);
        for (const auto& link : visibleLinks_) {
            if (pos >= link.start && pos < (link.start + link.length)) {
                outPayload = link.payload;
                outText = link.text;
                return true;
            }
        }
        return false;
    }

    void selectWordAt(HWND hwnd, size_t pos) {
        std::lock_guard lock(dataMutex_);
        if (visibleBuffer_.empty()) return;
        pos = std::min(pos, visibleBuffer_.size() - 1);

        auto isWordChar = [](wchar_t ch) {
            return std::iswalnum(ch) || ch == L'_' || ch == L'-' || ch == L'.';
            };

        size_t start = pos;
        size_t end = pos;
        if (isWordChar(visibleBuffer_[pos])) {
            while (start > 0 && isWordChar(visibleBuffer_[start - 1])) --start;
            while (end < visibleBuffer_.size() && isWordChar(visibleBuffer_[end])) ++end;
        }
        else {
            end = std::min(visibleBuffer_.size(), pos + 1);
        }
        selAnchor_ = start;
        selActive_ = end;
        updateCaretPosition(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void setAllBlocksExpanded(bool expanded) {
        {
            std::lock_guard lock(dataMutex_);
            for (auto& b : blocks_) {
                b.isExpanded = expanded;
            }
            layoutDirty_ = true;
        }
        requestRedraw(false);
    }

    void copySelectionToClipboard(HWND hwnd) {
        std::wstring selectedText;
        {
            std::lock_guard lock(dataMutex_);
            size_t a = std::min(selAnchor_, visibleBuffer_.size());
            size_t b = std::min(selActive_, visibleBuffer_.size());
            size_t start = std::min(a, b);
            size_t len = std::max(a, b) - start;
            if (len == 0) return;
            selectedText = visibleBuffer_.substr(start, len);
        }

        std::wstring crlfText;
        crlfText.reserve(selectedText.size() + 32);
        for (size_t i = 0; i < selectedText.size(); ++i) {
            if (selectedText[i] == L'\n' && (i == 0 || selectedText[i - 1] != L'\r')) {
                crlfText.push_back(L'\r');
            }
            crlfText.push_back(selectedText[i]);
        }

        if (!OpenClipboard(hwnd)) return;
        EmptyClipboard();
        size_t bytes = (crlfText.size() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hMem) {
            void* ptr = GlobalLock(hMem);
            if (ptr) {
                memcpy(ptr, crlfText.c_str(), bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
            else {
                GlobalFree(hMem);
            }
        }
        CloseClipboard();
    }

    void selectAll(HWND hwnd) {
        {
            std::lock_guard lock(dataMutex_);
            selAnchor_ = 0;
            selActive_ = visibleBuffer_.size();
        }
        updateCaretPosition(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void showFontDialog(HWND hwnd) {
        LOGFONTW lf{};
        {
            std::lock_guard lock(dataMutex_);
            wcsncpy_s(lf.lfFaceName, fontFamily_.c_str(), _TRUNCATE);
            HDC hdc = GetDC(hwnd);
            lf.lfHeight = -MulDiv(static_cast<int>(fontSize_), GetDeviceCaps(hdc, LOGPIXELSY), 96);
            ReleaseDC(hwnd, hdc);
            lf.lfWeight = (fontWeight_ >= DWRITE_FONT_WEIGHT_BOLD) ? FW_BOLD : FW_NORMAL;
            lf.lfItalic = (fontStyle_ == DWRITE_FONT_STYLE_ITALIC) ? TRUE : FALSE;
        }

        CHOOSEFONTW cf{};
        cf.lStructSize = sizeof(CHOOSEFONTW);
        cf.hwndOwner = hwnd;
        cf.lpLogFont = &lf;
        cf.Flags = CF_SCREENFONTS | CF_FIXEDPITCHONLY | CF_INITTOLOGFONTSTRUCT;

        if (ChooseFontW(&cf)) {
            HDC hdc = GetDC(hwnd);
            float newSizeDip = static_cast<float>(MulDiv(-lf.lfHeight, 96, GetDeviceCaps(hdc, LOGPIXELSY)));
            ReleaseDC(hwnd, hdc);
            setFont(
                lf.lfFaceName,
                std::max(8.0f, newSizeDip),
                (lf.lfWeight >= FW_BOLD) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                lf.lfItalic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL
            );
        }
    }

    void showContextMenu(HWND hwnd, int screenX, int screenY) {
        HMENU hMenu = CreatePopupMenu();
        if (!hMenu) return;

        bool hasSelection = false, hasText = false, hasBlocks = false, lineNums = false, wrap = false;
        ConsoleThemeMode curTheme = ConsoleThemeMode::Dark;
        {
            std::lock_guard lock(dataMutex_);
            hasSelection = (selAnchor_ != selActive_);
            hasText = !visibleBuffer_.empty();
            hasBlocks = !blocks_.empty();
            lineNums = showLineNumbers_;
            wrap = wordWrap_;
            curTheme = themeMode_;
        }

        AppendMenuW(hMenu, MF_STRING | (hasSelection ? MF_ENABLED : MF_GRAYED), IDM_COPY, L"Копировать\tCtrl+C");
        AppendMenuW(hMenu, MF_STRING | (hasText ? MF_ENABLED : MF_GRAYED), IDM_SELECT_ALL, L"Выделить всё\tCtrl+A");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        if (hasBlocks) {
            AppendMenuW(hMenu, MF_STRING, IDM_EXPAND_ALL, L"Развернуть все блоки");
            AppendMenuW(hMenu, MF_STRING, IDM_COLLAPSE_ALL, L"Свернуть все блоки");
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        }
        AppendMenuW(hMenu, MF_STRING | (hasText ? MF_ENABLED : MF_GRAYED), IDM_CLEAR, L"Очистить");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (lineNums ? MF_CHECKED : MF_UNCHECKED),
            IDM_LINE_NUMBERS, L"Нумерация строк");
        AppendMenuW(hMenu, MF_STRING | (wrap ? MF_CHECKED : MF_UNCHECKED),
            IDM_WORD_WRAP, L"Перенос длинных строк");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (curTheme == ConsoleThemeMode::Dark ? MF_CHECKED : MF_UNCHECKED),
            IDM_THEME_DARK, L"Тёмная тема");
        AppendMenuW(hMenu, MF_STRING | (curTheme == ConsoleThemeMode::Light ? MF_CHECKED : MF_UNCHECKED),
            IDM_THEME_LIGHT, L"Светлая тема");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FONT, L"Шрифт...");

        TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd, nullptr);
        DestroyMenu(hMenu);
    }

    bool isAtBottom(HWND hwnd) const {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        float viewH = static_cast<float>(rc.bottom - rc.top);
        return (scrollY_ + viewH) >= (contentHeight_ - 15.0f);
    }

    void scrollToBottom(HWND hwnd) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        float viewH = static_cast<float>(rc.bottom - rc.top);
        scrollY_ = std::max(0.0f, contentHeight_ - viewH);
        updateScrollBars(hwnd);
    }
    bool handleKeyDown(HWND hwnd, WPARAM wParam) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

        KeyDownCallback keyCb;
        {
            std::lock_guard lock(dataMutex_);
            keyCb = onKeyDown_;
        }
        if (keyCb && keyCb(wParam, ctrl, shift)) return true;

        if (ctrl && (wParam == 'C' || wParam == VK_INSERT)) {
            copySelectionToClipboard(hwnd);
            return true;
        }
        if (ctrl && wParam == 'A') {
            selectAll(hwnd);
            return true;
        }

        if (wParam == VK_RETURN || wParam == VK_SPACE || (ctrl && (wParam == VK_OEM_MINUS || wParam == VK_OEM_PLUS))) {
            int targetBlock = -1;
            bool curExpanded = true;
            {
                std::lock_guard lock(dataMutex_);
                for (const auto& line : visibleLines_) {
                    if (line.isBlockHeader && selActive_ >= line.startChar && selActive_ <= line.endChar) {
                        targetBlock = line.blockId;
                        curExpanded = line.isExpanded;
                        break;
                    }
                }
            }
            if (targetBlock >= 0) {
                bool nextState = (ctrl && wParam == VK_OEM_MINUS) ? false :
                    (ctrl && wParam == VK_OEM_PLUS) ? true : !curExpanded;
                setBlockExpanded(targetBlock, nextState);
                return true;
            }
            if (wParam == VK_RETURN || wParam == VK_SPACE) return false;
        }

        size_t newPos = selActive_;
        bool moved = false;

        {
            std::lock_guard lock(dataMutex_);
            size_t len = visibleBuffer_.size();
            if (len == 0) return false;
            newPos = std::min(selActive_, len);

            switch (wParam) {
            case VK_LEFT:
                if (newPos > 0) --newPos;
                moved = true;
                break;
            case VK_RIGHT:
                if (newPos < len) ++newPos;
                moved = true;
                break;
            case VK_HOME:
                if (ctrl) {
                    newPos = 0;
                }
                else {
                    while (newPos > 0 && visibleBuffer_[newPos - 1] != L'\n') --newPos;
                }
                moved = true;
                break;
            case VK_END:
                if (ctrl) {
                    newPos = len;
                }
                else {
                    while (newPos < len && visibleBuffer_[newPos] != L'\n') ++newPos;
                }
                moved = true;
                break;
            case VK_UP:
            case VK_DOWN:
            case VK_PRIOR:
            case VK_NEXT: {
                if (!textLayout_) break;
                float cx = 0.0f, cy = 0.0f;
                DWRITE_HIT_TEST_METRICS hm{};
                if (SUCCEEDED(textLayout_->HitTestTextPosition(static_cast<UINT32>(newPos), FALSE, &cx, &cy, &hm))) {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    float pageH = static_cast<float>(std::max(1L, rc.bottom - rc.top));
                    float deltaY = (wParam == VK_UP) ? -hm.height :
                        (wParam == VK_DOWN) ? hm.height :
                        (wParam == VK_PRIOR) ? -pageH : pageH;
                    BOOL trailing = FALSE, inside = FALSE;
                    DWRITE_HIT_TEST_METRICS hit{};
                    if (SUCCEEDED(textLayout_->HitTestPoint(cx + 1.0f, cy + hm.height * 0.5f + deltaY, &trailing, &inside, &hit))) {
                        newPos = std::min<size_t>(hit.textPosition + (trailing ? hit.length : 0), len);
                        moved = true;
                    }
                }
                break;
            }
            default:
                break;
            }

            if (moved) {
                selActive_ = newPos;
                if (!shift) selAnchor_ = newPos;
            }
        }

        if (moved) {
            updateCaretPosition(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return moved;
    }

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        D2DConsole* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<D2DConsole*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        }
        else {
            self = reinterpret_cast<D2DConsole*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }

        if (self) {
            try {
                return self->wndProc(hwnd, msg, wParam, lParam);
            }
            catch (...) {
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    LRESULT wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            onPaint(hwnd);
            return 0;

        case WM_SIZE: {
            UINT w = LOWORD(lParam);
            UINT h = HIWORD(lParam);
            if (renderTarget_) {
                renderTarget_->Resize(D2D1::SizeU(std::max(1U, w), std::max(1U, h)));
            }
            {
                std::lock_guard lock(dataMutex_);
                if (wordWrap_) {
                    layoutDirty_ = true;
                }
            }
            if (layoutDirty_) rebuildTextLayout(hwnd);
            updateScrollBars(hwnd);
            if (!autoScrollPaused_) scrollToBottom(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);

            ResizeCallback resizeCb;
            {
                std::lock_guard lock(dataMutex_);
                resizeCb = onResize_;
            }
            if (resizeCb) resizeCb();
            return 0;
        }

        case WM_APP_UPDATE_TEXT: {
            bool isAppended = (wParam != 0);
            rebuildTextLayout(hwnd);
            if (isAppended && !autoScrollPaused_) scrollToBottom(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_SETFOCUS: {
            int caretH = static_cast<int>(fontSize_ * 1.25f);
            CreateCaret(hwnd, nullptr, 2, std::max(12, caretH));
            hasCaret_ = true;
            updateCaretPosition(hwnd);
            ShowCaret(hwnd);
            return 0;
        }

        case WM_KILLFOCUS:
            if (hasCaret_) {
                HideCaret(hwnd);
                DestroyCaret();
                hasCaret_ = false;
            }
            return 0;

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (hitTestGutterBlock(pt.x, pt.y) >= 0) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                bool inside = false;
                size_t pos = hitTestMouse(pt.x, pt.y, &inside);
                std::wstring dummyPayload, dummyText;
                if (inside && findLinkAtPosition(pos, dummyPayload, dummyText)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                return TRUE;
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);

            int blockId = hitTestGutterBlock(mx, my);
            if (blockId >= 0) {
                bool expanded = true;
                {
                    std::lock_guard lock(dataMutex_);
                    expanded = blocks_[blockId].isExpanded;
                }
                setBlockExpanded(blockId, !expanded);
                return 0;
            }

            SetCapture(hwnd);
            size_t pos = hitTestMouse(mx, my);
            {
                std::lock_guard lock(dataMutex_);
                if (GetKeyState(VK_SHIFT) & 0x8000) {
                    selActive_ = pos;
                }
                else {
                    selAnchor_ = pos;
                    selActive_ = pos;
                }
                isSelecting_ = true;
            }
            updateCaretPosition(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);
            if (mx <= static_cast<int>(totalGutterWidth())) return 0;

            bool inside = false;
            size_t pos = hitTestMouse(mx, my, &inside);
            std::wstring payload, linkText;
            if (inside && findLinkAtPosition(pos, payload, linkText)) {
                LinkCallback cbCopy;
                {
                    std::lock_guard lock(dataMutex_);
                    cbCopy = onLinkDoubleClick_;
                }
                if (cbCopy) {
                    cbCopy(payload, linkText);
                }
                return 0;
            }
            selectWordAt(hwnd, pos);
            return 0;
        }

        case WM_MOUSEMOVE:
            if (isSelecting_) {
                size_t pos = hitTestMouse(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                {
                    std::lock_guard lock(dataMutex_);
                    selActive_ = pos;
                }
                updateCaretPosition(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONUP:
            if (isSelecting_) {
                isSelecting_ = false;
                ReleaseCapture();
            }
            return 0;

        case WM_VSCROLL: {
            SCROLLINFO si{ sizeof(SCROLLINFO), SIF_ALL };
            GetScrollInfo(hwnd, SB_VERT, &si);
            int pos = si.nPos;
            int lineStep = static_cast<int>(fontSize_ * 1.4f);
            switch (LOWORD(wParam)) {
            case SB_LINEUP:     pos -= lineStep; break;
            case SB_LINEDOWN:   pos += lineStep; break;
            case SB_PAGEUP:     pos -= static_cast<int>(si.nPage); break;
            case SB_PAGEDOWN:   pos += static_cast<int>(si.nPage); break;
            case SB_THUMBTRACK: pos = si.nTrackPos; break;
            default: break;
            }
            scrollY_ = static_cast<float>(pos);
            updateScrollBars(hwnd);
            autoScrollPaused_ = !isAtBottom(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_HSCROLL: {
            SCROLLINFO si{ sizeof(SCROLLINFO), SIF_ALL };
            GetScrollInfo(hwnd, SB_HORZ, &si);
            int pos = si.nPos;
            int step = static_cast<int>(fontSize_);
            switch (LOWORD(wParam)) {
            case SB_LINELEFT:   pos -= step; break;
            case SB_LINERIGHT:  pos += step; break;
            case SB_PAGELEFT:   pos -= static_cast<int>(si.nPage); break;
            case SB_PAGERIGHT:  pos += static_cast<int>(si.nPage); break;
            case SB_THUMBTRACK: pos = si.nTrackPos; break;
            default: break;
            }
            scrollX_ = static_cast<float>(pos);
            updateScrollBars(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            float step = fontSize_ * 3.0f;
            if (GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) {
                scrollX_ -= (delta / 120.0f) * step;
            }
            else {
                scrollY_ -= (delta / 120.0f) * step;
            }
            updateScrollBars(hwnd);
            autoScrollPaused_ = !isAtBottom(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_KEYDOWN:
            if (handleKeyDown(hwnd, wParam)) return 0;
            break;

        case WM_CONTEXTMENU: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (x == -1 && y == -1) {
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                x = rc.left + 20;
                y = rc.top + 20;
            }
            showContextMenu(hwnd, x, y);
            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
            case IDM_COPY:         copySelectionToClipboard(hwnd); return 0;
            case IDM_SELECT_ALL:   selectAll(hwnd); return 0;
            case IDM_EXPAND_ALL:   setAllBlocksExpanded(true); return 0;
            case IDM_COLLAPSE_ALL: setAllBlocksExpanded(false); return 0;
            case IDM_CLEAR:        clear(); return 0;
            case IDM_LINE_NUMBERS: setShowLineNumbers(!showLineNumbers()); return 0;
            case IDM_WORD_WRAP:    setWordWrap(!wordWrap()); return 0;
            case IDM_THEME_DARK:   setTheme(ConsoleThemeMode::Dark); return 0;
            case IDM_THEME_LIGHT:  setTheme(ConsoleThemeMode::Light); return 0;
            case IDM_FONT:         showFontDialog(hwnd); return 0;
            }
            break;
        }

        case WM_CLOSE:
            saveSettings();
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            discardDeviceResources();
            hwnd_ = nullptr;
            if (isStandaloneThread_) {
                PostQuitMessage(0);
            }
            return 0;
        }

        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};
