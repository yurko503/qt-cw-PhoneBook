#pragma once

#include <memory>
#include <string>
#include <vector>

struct Phone {
    std::string type;
    std::string number;
};

struct Contact {
    std::string first, last, middle, address, birth, email;
    std::vector<Phone> phones;
};

enum class Field { Last, First, Middle, Address, Birth, Email, Phones };
std::string value(const Contact &contact, Field field);
std::string folded(const std::string &text);
std::string today();
void validate(Contact &contact);

class Storage {
public:
    virtual ~Storage() = default;
    virtual std::vector<Contact> load() = 0;
    virtual void save(const std::vector<Contact> &contacts) = 0;
};

class FileStorage final : public Storage {
public:
    explicit FileStorage(std::string path);
    std::vector<Contact> load() override;
    void save(const std::vector<Contact> &contacts) override;
private:
    std::string path_;
};

class PhoneBook {
public:
    explicit PhoneBook(std::unique_ptr<Storage> storage);
    const std::vector<Contact> &contacts() const { return contacts_; }
    void add(Contact contact);
    void update(std::size_t index, Contact contact);
    void remove(std::size_t index);
private:
    void commit(std::vector<Contact> next);
    std::unique_ptr<Storage> storage_;
    std::vector<Contact> contacts_;
};
