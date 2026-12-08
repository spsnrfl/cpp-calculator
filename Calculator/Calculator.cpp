#include <windows.h>

#include <clocale>
#include <cctype>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstdio>

using namespace std;

string expression;
int position = 0;

typedef double (*CalculateFunction)(const double*, int);
typedef int (*GetArgumentCountFunction)();
typedef const char* (*GetNameFunction)();

bool pluginsInitialized = false;

struct Plugin {
    HMODULE library = nullptr;
    CalculateFunction calculate = nullptr;
    GetArgumentCountFunction getArgumentCount = nullptr;
};

map<string, Plugin>& getPluginFunctions()
{
    static map<string, Plugin> pluginFunctions;
    pluginsInitialized = true;
    return pluginFunctions;
}

double parseExpression();

void skipSpaces();

double parseFunction()
{
    skipSpaces();

    size_t start = position;

    while (position < expression.size() &&
        (isalpha(static_cast<unsigned char>(expression[position])) ||
            expression[position] == '_')) {
        position++;
    }

    if (start == position) {
        throw runtime_error("Ожидалось название функции");
    }

    string name = expression.substr(start, position - start);

    skipSpaces();

    if (position >= expression.size() || expression[position] != '(') {
        throw runtime_error("После названия функции ожидалась скобка");
    }

    position++;

    vector<double> args;

    skipSpaces();

    if (position < expression.size() && expression[position] != ')') {
        while (true) {
            args.push_back(parseExpression());

            skipSpaces();

            if (position < expression.size() && expression[position] == ',') {
                position++;
            }
            else {
                break;
            }
        }
    }

    skipSpaces();

    if (position >= expression.size() || expression[position] != ')') {
        throw runtime_error("Нет закрывающей скобки функции");
    }

    position++;

    auto it = getPluginFunctions().find(name);

    if (it == getPluginFunctions().end()) {
        throw runtime_error("Неизвестная функция: " + name);
    }

    if (args.size() != static_cast<size_t>(it->second.getArgumentCount())) {
        throw runtime_error("Неверное количество аргументов функции " + name);
    }

    try {
        return it->second.calculate(
            args.data(),
            static_cast<int>(args.size())
        );
    }
    catch (const exception& error) {
        throw runtime_error(
            "Ошибка плагина " + name + ": " + error.what()
        );
    }
    catch (...) {
        throw runtime_error("Неизвестная ошибка внутри плагина " + name);
    }
}

// Пропуск пробелов.
void skipSpaces()
{
    while (position < expression.size() &&
        isspace(static_cast<unsigned char>(expression[position]))) {
        position++;
    }
}

// Чтение числа или выражения в скобках.
double parseNumber()
{
    skipSpaces();

    if (position < expression.size() && expression[position] == '(') {
        position++;

        double result = parseExpression();

        skipSpaces();
        if (position >= expression.size() || expression[position] != ')') {
            throw runtime_error("Нет закрывающей скобки");
        }

        position++;
        return result;
    }

    if (position < expression.size() && expression[position] == '-') {
        position++;
        return -parseNumber();
    }

    if (position < expression.size() && expression[position] == '+') {
        position++;
        return parseNumber();
    }

    skipSpaces();

    if (position < expression.size() &&
        (isalpha(static_cast<unsigned char>(expression[position])) ||
            expression[position] == '_')) {
        return parseFunction();
    }

    size_t start = position;

    while (position < expression.size() &&
        (isdigit(static_cast<unsigned char>(expression[position])) ||
            expression[position] == '.')) {
        position++;
    }

    if (start == position) {
        throw runtime_error("Ожидалось число");
    }

    return stod(expression.substr(start, position - start));
}

// Возведение в степень через плагин.
double parsePower()
{
    double base = parseNumber();

    skipSpaces();

    if (position < expression.size() && expression[position] == '^') {
        position++;

        double exponent = parsePower();

        auto it = getPluginFunctions().find("power");

        if (it == getPluginFunctions().end()) {
            throw runtime_error("Плагин power не загружен");
        }

        try {
            double args[2] = { base, exponent };
            base = it->second.calculate(args, 2);
        }
        catch (const exception& error) {
            throw runtime_error(
                "Ошибка плагина power: " + string(error.what())
            );
        }
        catch (...) {
            throw runtime_error("Неизвестная ошибка внутри плагина power");
        }
    }

    return base;
}

// Умножение и деление.
double parseTerm()
{
    double result = parsePower();

    while (true) {
        skipSpaces();

        if (position < expression.size() && expression[position] == '*') {
            position++;
            result *= parsePower();
        }
        else if (position < expression.size() && expression[position] == '/') {
            position++;

            double divisor = parsePower();

            if (divisor == 0) {
                throw runtime_error("Деление на ноль");
            }

            result /= divisor;
        }
        else {
            break;
        }
    }

    return result;
}

// Сложение и вычитание.
double parseExpression()
{
    double result = parseTerm();

    while (true) {
        skipSpaces();

        if (position < expression.size() && expression[position] == '+') {
            position++;
            result += parseTerm();
        }
        else if (position < expression.size() && expression[position] == '-') {
            position++;
            result -= parseTerm();
        }
        else {
            break;
        }
    }

    return result;
}

// Поиск DLL-файлов в папке plugins.
vector<string> findPlugins()
{
    vector<string> plugins;

    WIN32_FIND_DATAA fileData;

    HANDLE searchHandle = FindFirstFileA(
        "plugins\\*.dll",
        &fileData
    );

    if (searchHandle == INVALID_HANDLE_VALUE) {
        return plugins;
    }

    do {
        if (!(fileData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            plugins.push_back(fileData.cFileName);
        }
    } while (FindNextFileA(searchHandle, &fileData));

    FindClose(searchHandle);

    return plugins;
}

// Загрузка одного плагина.
void loadPlugin(const string& pluginName)
{
    string path = "plugins\\" + pluginName;

    cout << "\nЗагрузка плагина: " << pluginName << '\n';

    HMODULE library = LoadLibraryA(path.c_str());

    if (library == nullptr) {
        cout << "Не удалось загрузить плагин. Код ошибки: " << GetLastError() << '\n';
        return;
    }

    CalculateFunction calculate =
        reinterpret_cast<CalculateFunction>(
            GetProcAddress(library, "calculate")
            );

    GetNameFunction getName =
        reinterpret_cast<GetNameFunction>(
            GetProcAddress(library, "getName")
            );

    GetArgumentCountFunction getArgumentCount =
        reinterpret_cast<GetArgumentCountFunction>(
            GetProcAddress(library, "getArgumentCount")
            );

    if (calculate == nullptr ||
        getName == nullptr ||
        getArgumentCount == nullptr) {
        cout << "В DLL отсутствуют необходимые функции" << '\n';
        FreeLibrary(library);
        return;
    }

    const char* functionName = getName();

    if (functionName == nullptr || string(functionName).empty()) {
        cout << "У плагина отсутствует имя функции" << '\n';
        FreeLibrary(library);
        return;
    }

    string name = functionName;

    if (getPluginFunctions().find(name) != getPluginFunctions().end()) {
        cout << "Функция " << name << " уже зарегистрирована. Плагин пропущен." << '\n';
        FreeLibrary(library);
        return;
    }

    cout << "Название функции: " << name << '\n';
    cout << "Количество аргументов: " << getArgumentCount() << '\n';

    Plugin newPlugin;
    newPlugin.library = library;
    newPlugin.calculate = calculate;
    newPlugin.getArgumentCount = getArgumentCount;

    getPluginFunctions()[name] = newPlugin;

    try {
        if (name == "power") {
            double args[2] = { 2, 4 };
            cout << "Проверка: 2 и 4 -> " << calculate(args, 2) << '\n';
        }
        else if (name == "sin") {
            double args[1] = { 90 };
            cout << "Проверка: sin(90) -> " << calculate(args, 1) << '\n';
        }
    }
    catch (const exception& error) {
        cout << "Ошибка плагина: " << error.what() << '\n';
    }
}

// Загрузка и регистрация всех найденных плагинов.
void loadPlugins()
{
    vector<string> plugins = findPlugins();

    if (plugins.empty()) {
        cout << "В папке plugins не найдено DLL-плагинов." << '\n';
    }

    cout << "Найдено плагинов: " << plugins.size() << '\n';

    for (const string& plugin : plugins) {
        cout << plugin << '\n';
    }

    for (const string& plugin : plugins) {
        loadPlugin(plugin);
    }
}

// Основной цикл ввода и вычисления выражений.
void runCalculator()
{
    cout << "Калькулятор. Введите выражение или exit для выхода." << '\n';

    while (true) {
        cout << "> ";

        if (!getline(cin, expression)) {
            break;
        }

        if (expression == "exit") {
            break;
        }

        position = 0;

        try {
            double result = parseExpression();

            skipSpaces();

            if (position != expression.size()) {
                throw runtime_error("Лишние символы в выражении");
            }

            cout << "= " << result << '\n';
        }
        catch (const exception& error) {
            cout << "Ошибка: " << error.what() << '\n';
        }
    }
}

// Освобождение загруженных библиотек.
void unloadPlugins() {
    if (!pluginsInitialized) {
        return;
    }
    for (auto& item : getPluginFunctions()) {
        if (item.second.library != nullptr) {
            FreeLibrary(item.second.library);
            item.second.library = nullptr;
        }
    }
    getPluginFunctions().clear();
}

int main() {
    try {
        setlocale(LC_ALL, "Russian");

        char currentPath[MAX_PATH];

        GetCurrentDirectoryA(MAX_PATH, currentPath);

        cout << "Рабочая папка: " << currentPath << '\n';

        loadPlugins();

        runCalculator();

        unloadPlugins();
    }
    catch (const exception& e)
    {
        fprintf(stderr, "Ошибка: %s\n", e.what());
        return 1;
    }
    catch (...)
    {
        fputs("Неизвестная критическая ошибка.\n", stderr);
        return 1;
    }
    return 0;
}