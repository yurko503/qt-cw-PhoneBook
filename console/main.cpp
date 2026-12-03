#include "phonebook.h"

#include <algorithm>
#include <iostream>
#include <numeric>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
std::string ask(const std::string &prompt)
{
    std::cout << prompt;
    std::string result;
    std::getline(std::cin, result);
    return result;
}

std::size_t number(const std::string &text, std::size_t max)
{
    std::size_t length = 0;
    const auto n = std::stoull(text, &length);
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos ||
        length != text.size() || n == 0 || n > max)
        throw std::runtime_error("Введите номер из списка.");
    return static_cast<std::size_t>(n);
}

Contact readContact(const Contact *previous = nullptr)
{
    const auto field = [previous](const char *name, const std::string &old) {
        if (!previous)
            return ask(std::string(name) + ": ");
        const auto input = ask(std::string(name) + " [" + old + "] (пусто — оставить, / — очистить): ");
        if (input.empty())
            return old;
        return input == "/" ? std::string() : input;
    };
    Contact c = previous ? *previous : Contact{};
    c.last = field("Фамилия", c.last);
    c.first = field("Имя", c.first);
    c.middle = field("Отчество", c.middle);
    c.address = field("Адрес", c.address);
    c.birth = field("Дата рождения (ГГГГ-ММ-ДД)", c.birth);
    c.email = field("Email", c.email);
    if (!previous || ask("Заменить список телефонов? (1 — да): ") == "1") {
        c.phones.clear();
        const std::string types[] = {"Рабочий", "Домашний", "Служебный"};
        while (std::cin) {
            const auto digits = ask("Телефон (Enter — закончить): ");
            if (digits.empty())
                break;
            const auto type = number(ask("1 — рабочий, 2 — домашний, 3 — служебный: "), 3);
            c.phones.push_back({types[type - 1], digits});
        }
    }
    if (!std::cin)
        throw std::runtime_error("Ввод прерван.");
    return c;
}

void list(const PhoneBook &book, Field order, bool search)
{
    const auto &contacts = book.contacts();
    std::string filters[7];
    if (search) {
        const char *labels[] = {"Фамилия", "Имя", "Отчество", "Адрес", "Дата", "Email", "Телефоны"};
        for (int i = 0; i < 7; ++i)
            filters[i] = folded(ask(std::string(labels[i]) + " (Enter — любое): "));
    }
    std::vector<std::size_t> indices(contacts.size());
    std::iota(indices.begin(), indices.end(), 0);
    std::stable_sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
        return folded(value(contacts[a], order)) < folded(value(contacts[b], order));
    });
    bool found = false;
    for (const auto index : indices) {
        const auto &c = contacts[index];
        bool matches = true;
        for (int i = 0; i < 7; ++i)
            matches = matches && folded(value(c, static_cast<Field>(i))).find(filters[i]) != std::string::npos;
        if (!matches)
            continue;
        found = true;
        std::cout << index + 1 << ". ";
        for (int i = 0; i < 7; ++i)
            std::cout << (i ? " | " : "") << value(c, static_cast<Field>(i));
        std::cout << '\n';
    }
    if (!found)
        std::cout << "Нет контактов.\n";
}
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        PhoneBook book(std::make_unique<FileStorage>(argc > 1 ? argv[1] : "contacts.txt"));
        Field order = Field::Last;
        while (std::cin) {
            const auto cmd = ask("\n1 — список, 2 — добавить, 3 — изменить, 4 — удалить, 5 — поиск, 6 — сортировка, 0 — выход\n> ");
            if (!std::cin || cmd == "0")
                break;
            try {
                if (cmd == "1") list(book, order, false);
                else if (cmd == "2") book.add(readContact());
                else if (cmd == "3" || cmd == "4") {
                    list(book, order, false);
                    const auto i = number(ask("Номер записи: "), book.contacts().size()) - 1;
                    if (cmd == "3") book.update(i, readContact(&book.contacts().at(i)));
                    else if (ask("Удалить запись? (1 — да): ") == "1") book.remove(i);
                } else if (cmd == "5") list(book, order, true);
                else if (cmd == "6") {
                    order = static_cast<Field>(number(ask("1 — фамилия, 2 — имя, 3 — отчество, 4 — адрес, 5 — дата, 6 — email, 7 — телефоны: "), 7) - 1);
                    list(book, order, false);
                } else std::cout << "Неизвестная команда.\n";
            } catch (const std::exception &error) {
                std::cerr << "Ошибка: " << error.what() << '\n';
            }
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
