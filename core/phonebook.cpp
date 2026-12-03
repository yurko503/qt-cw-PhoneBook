#include "phonebook.h"
#include "unicode_letters.h"

#include <algorithm>
#include <cerrno>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#endif
#include <codecvt>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <locale>
#include <regex>
#include <stdexcept>
#include <utility>

namespace {
std::string trim(const std::string &text)
{
    const auto start = text.find_first_not_of(" \t\r\n\f\v");
    if (start == std::string::npos)
        return {};
    return text.substr(start, text.find_last_not_of(" \t\r\n\f\v") - start + 1);
}

std::u32string utf32(const std::string &text)
{
    return std::wstring_convert<std::codecvt_utf8<char32_t>, char32_t>().from_bytes(text);
}

bool letter(char32_t ch)
{
    const auto end = std::end(letterRanges);
    const auto range = std::lower_bound(std::begin(letterRanges), end, ch,
                                        [](const auto &item, char32_t c) { return item[1] < c; });
    return range != end && (*range)[0] <= ch;
}

bool validName(const std::string &name)
{

    static const std::regex structure(R"([^0-9 -](.*[^-])?)");
    if (name.empty() || name.back() == '-' || !std::regex_match(name, structure))
        return false;
    const auto chars = utf32(name);
    return letter(chars.front()) && std::all_of(chars.begin(), chars.end(), [](char32_t ch) {
        return letter(ch) || (ch >= U'0' && ch <= U'9') || ch == U' ' || ch == U'-';
    });
}

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}
}

std::string today()
{
    const auto now = std::time(nullptr);
    char buffer[11] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", std::localtime(&now));
    return buffer;
}

std::string value(const Contact &c, Field field)
{
    switch (field) {
    case Field::Last: return c.last;
    case Field::First: return c.first;
    case Field::Middle: return c.middle;
    case Field::Address: return c.address;
    case Field::Birth: return c.birth;
    case Field::Email: return c.email;
    case Field::Phones: {
        std::string result;
        for (const auto &phone : c.phones) {
            if (!result.empty())
                result += "; ";
            result += phone.type + " " + phone.number;
        }
        return result;
    }
    }
    return {};
}

std::string folded(const std::string &text)
{
    auto chars = utf32(text);
    for (auto &ch : chars) {
        if ((ch >= U'A' && ch <= U'Z') || (ch >= U'А' && ch <= U'Я'))
            ch += 32;
        else if (ch == U'Ё')
            ch = U'ё';
    }
    return std::wstring_convert<std::codecvt_utf8<char32_t>, char32_t>().to_bytes(chars);
}

void validate(Contact &c)
{
    static const std::regex email(R"([A-Za-z0-9]+@[A-Za-z0-9]+(\.[A-Za-z0-9]+)*)");
    static const std::regex at(R"([ \t]*@[ \t]*)");
    static const std::regex date(R"([0-9]{4}-[0-9]{2}-[0-9]{2})");
    static const std::regex phone(R"((\+7|8)([0-9]{10}| [0-9]{3}-[0-9]{3}-[0-9]{4}|\([0-9]{3}\)([0-9]{7}|[0-9]{3}-[0-9]{2}-[0-9]{2})))");
    static const std::regex address(R"([^[:cntrl:]]*)");
    for (auto *field : {&c.first, &c.last, &c.middle, &c.address, &c.birth, &c.email})
        *field = trim(*field);
    c.email = std::regex_replace(c.email, at, "@");
    require(validName(c.first), "Некорректное имя.");
    require(validName(c.last), "Некорректная фамилия.");
    require(c.middle.empty() || validName(c.middle), "Некорректное отчество.");
    require(std::regex_match(c.address, address), "Адрес должен быть записан в одну строку.");
    require(std::regex_match(c.email, email), "Введите корректный email.");
    if (!c.birth.empty()) {
        require(std::regex_match(c.birth, date), "Формат даты: ГГГГ-ММ-ДД.");
        const int y = std::stoi(c.birth.substr(0, 4));
        const int m = std::stoi(c.birth.substr(5, 2));
        const int d = std::stoi(c.birth.substr(8, 2));
        const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        const bool leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
        require(y > 0 && m >= 1 && m <= 12 && d >= 1 &&
                    d <= days[m - 1] + (m == 2 && leap) && c.birth < today(),
                "Введите существующую дату рождения раньше сегодняшней.");
    }
    require(!c.phones.empty(), "Добавьте хотя бы один телефон.");
    for (auto &p : c.phones) {
        p.number = trim(p.number);
        require(p.type == "Рабочий" || p.type == "Домашний" || p.type == "Служебный",
                "Некорректный тип телефона.");
        require(std::regex_match(p.number, phone), "Проверьте номер. Пример записи: +7 812-123-4567 или +78121234567.");
    }
}

FileStorage::FileStorage(std::string path) : path_(std::move(path)) {}

std::vector<Contact> FileStorage::load()
{
    errno = 0;
    std::ifstream input(std::filesystem::u8path(path_), std::ios::binary);
    if (!input && errno == ENOENT)
        return {};
    std::string version;
    require(static_cast<bool>(input >> version) && version == "PHONEBOOK1", "Не удалось прочитать файл справочника.");
    std::vector<Contact> contacts;
    while (input >> std::ws && input.peek() != std::char_traits<char>::eof()) {
        Contact c;
        std::size_t count = 0;
        require(static_cast<bool>(input >> std::quoted(c.first) >> std::quoted(c.last)
                  >> std::quoted(c.middle) >> std::quoted(c.address) >> std::quoted(c.birth)
                  >> std::quoted(c.email) >> count) && count > 0, "Повреждена запись контакта.");
        for (std::size_t i = 0; i < count; ++i) {
            Phone p;
            require(static_cast<bool>(input >> std::quoted(p.type) >> std::quoted(p.number)),
                    "Повреждена запись телефона.");
            c.phones.push_back(std::move(p));
        }
        validate(c);
        contacts.push_back(std::move(c));
    }
    require(!input.bad(), "Ошибка чтения файла.");
    return contacts;
}

void FileStorage::save(const std::vector<Contact> &contacts)
{
    const auto temp = path_ + ".tmp";
    try {
        std::ofstream output(std::filesystem::u8path(temp), std::ios::binary | std::ios::trunc);
        require(static_cast<bool>(output), "Не удалось создать временный файл.");
        output << "PHONEBOOK1\n";
        for (const auto &c : contacts) {
            output << std::quoted(c.first) << ' ' << std::quoted(c.last) << ' '
                   << std::quoted(c.middle) << ' ' << std::quoted(c.address) << ' '
                   << std::quoted(c.birth) << ' ' << std::quoted(c.email) << ' ' << c.phones.size() << '\n';
            for (const auto &p : c.phones)
                output << std::quoted(p.type) << ' ' << std::quoted(p.number) << '\n';
        }
        output.close();
        require(static_cast<bool>(output), "Не удалось сохранить контакты.");
#ifdef _WIN32
        std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> converter;
        require(MoveFileExW(converter.from_bytes(temp).c_str(), converter.from_bytes(path_).c_str(),
                            MOVEFILE_REPLACE_EXISTING) != 0, "Не удалось заменить файл справочника.");
#else
        require(std::rename(temp.c_str(), path_.c_str()) == 0, "Не удалось заменить файл справочника.");
#endif
    } catch (...) {
        std::error_code error;
        std::filesystem::remove(std::filesystem::u8path(temp), error);
        throw;
    }
}

PhoneBook::PhoneBook(std::unique_ptr<Storage> storage)
    : storage_(std::move(storage)), contacts_(storage_->load()) {}

void PhoneBook::commit(std::vector<Contact> next)
{
    storage_->save(next);
    contacts_.swap(next);
}

void PhoneBook::add(Contact contact)
{
    validate(contact);
    auto next = contacts_;
    next.push_back(std::move(contact));
    commit(std::move(next));
}

void PhoneBook::update(std::size_t index, Contact contact)
{
    validate(contact);
    auto next = contacts_;
    next.at(index) = std::move(contact);
    commit(std::move(next));
}

void PhoneBook::remove(std::size_t index)
{
    auto next = contacts_;
    require(index < next.size(), "Контакт не найден.");
    next.erase(next.begin() + index);
    commit(std::move(next));
}
