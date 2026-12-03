#pragma once

#include "phonebook.h"
#include <QSqlDatabase>

class QSettings;

class PostgresStorage final : public Storage {
public:
    explicit PostgresStorage(QSettings &settings);
    std::vector<Contact> load() override;
    void save(const std::vector<Contact> &contacts) override;
private:
    QSqlDatabase db_;
    qlonglong revision_ = 0;
};
