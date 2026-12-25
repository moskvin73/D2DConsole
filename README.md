# D2DConsole

> 🔗 **[Перейти в репозиторий GitHub (исходный код и шаблон VS 2022)](https://github.com/moskvin73/D2DConsole)** · 📦 **[Скачать весь проект (.zip)](https://github.com/moskvin73/D2DConsole/raw/main/templates/D2DConsole%20Unicode%20Application%20(C%2B%2B20).zip)**

**D2DConsole** — автономная header-only графическая консоль для Windows (C++20) на базе **Direct2D** и **DirectWrite** с поддержкой полноценного Unicode, цветных эмодзи, сворачиваемых блоков, кликабельных ссылок и встроенного поиска.

Библиотека избавляет от классических проблем стандартной консоли Windows (`cmd.exe` / `conhost` / `chcp 65001`) при работе со смешанными языками, шрифтами и диагностическим выводом.

## Основные возможности

* **Header-only архитектура:** достаточно подключить `d2d_console.hpp` (и при необходимости `d2d_console_search.hpp`). Системные библиотеки (`d2d1.lib`, `dwrite.lib`, `comdlg32.lib`, `dwmapi.lib`) линкуются автоматически через `#pragma comment(lib, ...)`.
* **Полный Unicode и цветные эмодзи:** корректная отрисовка смешанных строк (кириллица, армянский, японский, математические символы) и цветных шрифтовых эмодзи (`D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT`).
* **Два режима работы:**
  * самостоятельное окно в выделенном фоновом UI-потоке (`createStandalone`);
  * встраиваемый дочерний элемент управления `WS_CHILD` (`createChild`).
* **Сворачиваемые иерархические блоки (`+/-`):** вложенные группы логов с управлением мышью, клавиатурой (`Enter`, `Space`, `Ctrl+-`, `Ctrl++`) и RAII-обёрткой `ScopedBlock`.
* **Кликабельные гиперссылки:** подчёркнутые ссылки с произвольными скрытыми метаданными (`payload`) и обработкой двойного клика (`setOnLinkDoubleClick`).
* **Интерактивный поиск (`D2DConsoleSearch`):** панель поиска в стиле Visual Studio (`Ctrl+F`, `F3`, `Shift+F3`, `Esc`) с поддержкой регистра (`Aa`), целых слов (`[ab]`), регулярных выражений `std::wregex` (`.*`), поиска по выделению (`Sel`/`All`) и всплывающих D2D-подсказок.
* **Гибкая настройка и сохранение в `.ini`:** тёмная и светлая темы (включая заголовок окна DWM), нумерация строк, перенос длинных строк (`WordWrap`), выбор моноширинного шрифта и сохранение геометрии окна.

## Требования

* **ОС:** Windows 10 версии **2004 (сборка 19041)** или новее / Windows 11 *(требуется для переключения тёмной/светлой темы заголовка окна через `DWMWA_USE_IMMERSIVE_DARK_MODE`; на более ранних сборках Windows 10 консоль работает в штатном режиме со стандартным системным заголовком)*
* **Компилятор:** MSVC (Visual Studio 2022, набор инструментов `v143`) со стандартом **C++20** (`/std:c++20`)
* **Кодировка исходников:** UTF-8 с сигнатурой (BOM) или флаг компилятора `/utf-8`

## Быстрый старт

```cpp
#include "d2d_console.hpp"
#include "d2d_console_search.hpp"

int main() {
    D2DConsole con;
    D2DConsoleSearch search(con); // Подключаем панель поиска по Ctrl+F

    con.loadSettings(L"console.ini");
    if (!con.createStandalone(L"D2DConsole Demo", 950, 650)) {
        return 1;
    }

    con.println(L"Привет, мир! 🌍 | Բարև աշխարհ 🇦🇲 | こんにちは世界 🇯🇵", ConsoleColor::Success);

    con.waitForClose();
    return 0;
}
```
## Примеры всех форматов вывода

### 1. Семантические цвета (`ConsoleColor`)

В библиотеке предусмотрены 7 предопределённых семантических цветов, автоматически адаптирующихся под тёмную (`ConsoleThemeMode::Dark`) и светлую (`ConsoleThemeMode::Light`) темы:

```cpp
con.println(L"Обычный текст (ConsoleColor::Default)");
con.println(L"Информационное сообщение (ConsoleColor::Info)", ConsoleColor::Info);
con.println(L"Предупреждение (ConsoleColor::Warning)", ConsoleColor::Warning);
con.println(L"Ошибка выполнения (ConsoleColor::Error)", ConsoleColor::Error);
con.println(L"Операция завершена успешно (ConsoleColor::Success)", ConsoleColor::Success);
con.println(L"Вспомогательная служебная информация (ConsoleColor::Muted)", ConsoleColor::Muted);
con.printlnLink(L"Кликабельная ссылка (ConsoleColor::Link)", L"action:open_docs", ConsoleColor::Link);
```

### 2. Комбинированный вывод в одной строке (`print` + `printLink` + `println`)

Методы `print()` и `printLink()` позволяют собирать одну логическую строку из сегментов разного цвета, а `println()` завершает её:

```cpp
con.print(L"[12:45:01] ", ConsoleColor::Muted);
con.print(L"ERROR ", ConsoleColor::Error);
con.print(L"[SEM-022] ", ConsoleColor::Warning);
con.printLink(L"circuit.ma:14:9", L"C:\\Project\\circuit.ma|14|9");
con.println(L": Переопределение идентификатора 'R1'");
```

### 3. Сворачиваемые иерархические блоки (`+/-`)

Сворачиваемые блоки можно создавать как через RAII-обёртку `scopedBlock()` (автоматически закрывается при выходе из области видимости `{ ... }`), так и явными вызовами `beginBlock()` / `endBlock()`:

```cpp
// RAII-блок (развёрнут по умолчанию)
{
    auto root = con.scopedBlock(L"📦 Пакетная проверка схемы", ConsoleColor::Info, true);
    con.println(L"Инициализация решателя...", ConsoleColor::Muted);

    // Вложенный свёрнутый блок (expanded = false)
    {
        auto sub = con.scopedBlock(L"📄 Подробный дамп узлов (свёрнуто)", ConsoleColor::Default, false);
        con.println(L"Узел 1: U = 220.0 В");
        con.println(L"Узел 2: U = 127.0 В");
    }

    // Блок с кликабельным заголовком
    int blkId = con.beginBlock(L"⚠️ Предупреждения компилятора", ConsoleColor::Warning, true, L"warn_list");
    con.println(L"WARNING [SYS-050]: Точность LONG_REAL совпадает с REAL", ConsoleColor::Warning);
    con.endBlock();
}
```

### 4. Обработка двойного клика по ссылкам (`setOnLinkDoubleClick`)

Каждая ссылка хранит невидимую строку `payload`, которая передаётся в ваш обработчик при двойном клике:

```cpp
con.setOnLinkDoubleClick([&](std::wstring_view payload, std::wstring_view visibleText) {
    // Например, разбор "путь|строка|колонка" и открытие файла в редакторе
    con.println(L"Переход по ссылке: " + std::wstring(visibleText) +
                L" -> payload=[" + std::wstring(payload) + L"]", ConsoleColor::Info);
});
```

### 5. Цветные эмодзи и смешанные скрипты

DirectWrite автоматически переключает шрифтовые фолбэки (Segoe UI Emoji, Yu Gothic, Sylfaen и др.), сохраняя выравнивание и подсветку выделения:

```cpp
con.println(L"Статусы: ✅ Успех | ⚠️ Внимание | ❌ Ошибка | 🧪 Тест | ⚡ Цепь | 📊 Отчёт");
con.println(L"Языки: Русский 🇷🇺 | Հայերեն 🇦🇲 | 日本語 🇯🇵 | English 🇬🇧");
```

### 6. Встраивание в существующее окно как дочерний контрол (`WS_CHILD`)

Если у вашего приложения уже есть главное окно Win32 и свой цикл `GetMessage`, консоль можно встроить как дочерний элемент управления:

```cpp
// Внутри обработчика WM_CREATE родительского окна:
D2DConsole childConsole;
D2DConsoleSearch childSearch(childConsole);

HWND hChild = childConsole.createChild(parentHwnd, 10, 10, 800, 500, 101);
childConsole.println(L"Консоль встроена как WS_CHILD!", ConsoleColor::Success);

// Внутри WM_SIZE родительского окна:
// MoveWindow(hChild, 10, 10, newWidth - 20, newHeight - 20, TRUE);
```

### 7. Zero-Copy доступ к журналу и программная навигация

Для индексации, экспорта или внешнего поиска доступны неаллоцирующие методы просмотра буфера (`std::wstring_view`):

```cpp
// Построчный обход всех логических записей (включая свёрнутые блоки)
con.forEachEntry([](size_t index, std::wstring_view lineText, bool isBlockHeader) {
    if (lineText.find(L"ERROR") != std::wstring_view::npos) {
        // index можно передать в con.scrollToEntry(index, /*expandParents=*/true, /*selectLine=*/true)
    }
});

// Доступ ко всему текущему развёрнутому тексту в окне
con.withVisibleBuffer([](std::wstring_view visibleText) {
    size_t totalChars = visibleText.size();
});
```

### 8. Программное управление оформлением и `.ini`-настройками

Все настройки также доступны пользователю из контекстного меню по правому клику мыши в окне консоли:

```cpp
con.setTheme(ConsoleThemeMode::Light); // Переключить на светлую тему (включая заголовок окна DWM)
con.setShowLineNumbers(true);          // Показать номера логических строк
con.setWordWrap(true);                 // Включить перенос длинных строк
con.setFont(L"Cascadia Mono", 16.0f);  // Сменить шрифт и размер (DIP)
con.saveSettings();                    // Сохранить параметры в .ini файл
```

## Горячие клавиши

| Комбинация | Действие |
| :--- | :--- |
| `Ctrl + F` | Открыть панель поиска (подставляет выделенный однострочный текст или включает режим `Sel`) |
| `F3` / `Enter` | Перейти к следующему совпадению поиска |
| `Shift + F3` / `Shift + Enter` | Перейти к предыдущему совпадению поиска |
| `Esc` | Закрыть панель поиска и снять подсветку совпадений |
| `Ctrl + C` / `Ctrl + Insert` | Копировать выделенный текст в буфер обмена |
| `Ctrl + A` | Выделить весь видимый текст |
| `Enter` / `Space` (на заголовке блока) | Развернуть или свернуть текущий блок |
| `Ctrl + -` / `Ctrl + +` | Свернуть / развернуть текущий блок с клавиатуры |
| `Shift + Колесо мыши` | Горизонтальная прокрутка (при отключённом переносе строк) |
| Двойной клик по ссылке | Вызвать пользовательский обработчик `setOnLinkDoubleClick` |

## Шаблон проекта для Visual Studio 2022

В каталоге `templates/VS2022_D2DConsole/` находится готовый автономный проект-шаблон для Visual Studio 2022, в котором уже настроены:
* стандарт **C++20** (`/std:c++20`) и полная поддержка **UTF-8** (`/utf-8`);
* запуск без лишнего консольного окна `cmd.exe` (`/SUBSYSTEM:WINDOWS` с точкой входа `mainCRTStartup` под стандартный `int main()`);
* локальное подключение заголовков из каталога `include/`.

### Установка шаблона в Visual Studio 2022

1. Откройте папку `templates/VS2022_D2DConsole/` (или скопируйте готовый `.zip`-архив шаблона) в каталог пользовательских шаблонов Visual Studio 2022:
   ```text
   %USERPROFILE%\Documents\Visual Studio 2022\Templates\ProjectTemplates\Visual C++\
   ```
   *(Альтернативно: откройте `D2DConsoleApp.vcxproj` в Visual Studio 2022 и выполните **Проект → Экспорт шаблона... → Шаблон проекта**).*
2. Перезапустите Visual Studio 2022, нажмите **Создание проекта** и выберите **D2DConsole Unicode Application (C++20)**.


## Сборка документации (Doxygen)

Заголовочные файлы документированы в двуязычном формате Doxygen (`@if LANG_RU` / `@if LANG_EN`):

* Для генерации **русской** документации укажите в `Doxyfile`: `ENABLED_SECTIONS = LANG_RU`, `OUTPUT_LANGUAGE = Russian`.
* Для генерации **английской** документации укажите в `Doxyfile`: `ENABLED_SECTIONS = LANG_EN`, `OUTPUT_LANGUAGE = English`.

## Структура репозитория

```text
D2DConsole/
├── include/
│   ├── d2d_console.hpp                                # Основная header-only консоль (Direct2D + DirectWrite)
│   └── d2d_console_search.hpp                         # Оверлей поиска в стиле Visual Studio
├── templates/
│   └── D2DConsole Unicode Application (C++20).zip     # Готовый шаблон проекта для Visual Studio 2022
├── LICENSE                                            # Лицензия MIT
└── README.md                                          # Документация и примеры использования
```

## Лицензия

Проект распространяется под лицензией **MIT**. Подробности см. в файле `LICENSE`.
