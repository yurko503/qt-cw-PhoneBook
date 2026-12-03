#include "postgresstorage.h"

#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <stdexcept>

namespace {
void check(bool ok, const QSqlError &error)
{
    if (!ok)
        throw std::runtime_error(error.text().toStdString());
}

void run(QSqlQuery &query, const QString &sql)
{
    const bool ok = query.exec(sql);
    check(ok, query.lastError());
}

void prepare(QSqlQuery &query, const QString &sql)
{
    const bool ok = query.prepare(sql);
    check(ok, query.lastError());
}

void execute(QSqlQuery &query)
{
    const bool ok = query.exec();
    check(ok, query.lastError());
}

std::string str(const QSqlQuery &query, int column)
{
    return query.value(column).toString().toStdString();
}
}

PostgresStorage::PostgresStorage(QSettings &settings)
{
    if (!QSqlDatabase::isDriverAvailable("QPSQL"))
        throw std::runtime_error("Драйвер QPSQL отсутствует в выбранном комплекте Qt.");
    db_ = QSqlDatabase::addDatabase("QPSQL", "phonebook-postgres");
    db_.setHostName(settings.value("postgres/host", "127.0.0.1").toString());
    db_.setPort(settings.value("postgres/port", 5432).toInt());
    db_.setDatabaseName(settings.value("postgres/database", "phonebook").toString());
    db_.setUserName(settings.value("postgres/user", "phonebook").toString());
    db_.setPassword(qEnvironmentVariable("PHONEBOOK_DB_PASSWORD"));
    db_.setConnectOptions("connect_timeout=5");
    const bool ok = db_.open();
    check(ok, db_.lastError());
}

std::vector<Contact> PostgresStorage::load()
{
    QSqlQuery q(db_);
    run(q, "SELECT r.revision, c.id, c.first_name, c.last_name, c.middle_name, "
           "c.address, to_char(c.birth_date, 'YYYY-MM-DD'), c.email, p.kind, p.number "
           "FROM phonebook_revision r LEFT JOIN contacts c ON true "
           "LEFT JOIN phones p ON p.contact_id = c.id "
           "WHERE r.singleton ORDER BY c.id, p.position");
    std::vector<Contact> contacts;
    qlonglong previousId = 0;
    bool hasRevision = false;
    while (q.next()) {
        revision_ = q.value(0).toLongLong();
        hasRevision = true;
        if (q.value(1).isNull())
            continue;
        const auto id = q.value(1).toLongLong();
        if (contacts.empty() || id != previousId) {
            contacts.push_back({str(q, 2), str(q, 3), str(q, 4), str(q, 5), str(q, 6), str(q, 7), {}});
            previousId = id;
        }
        if (!q.value(8).isNull())
            contacts.back().phones.push_back({str(q, 8), str(q, 9)});
    }
    check(!q.lastError().isValid(), q.lastError());
    if (!hasRevision)
        throw std::runtime_error("Инициализируйте базу с помощью sql/schema.sql.");
    for (auto &contact : contacts)
        validate(contact);
    return contacts;
}

void PostgresStorage::save(const std::vector<Contact> &contacts)
{
    const bool started = db_.transaction();
    check(started, db_.lastError());
    try {
        QSqlQuery guard(db_);
        prepare(guard, "UPDATE phonebook_revision SET revision = revision + 1 "
                       "WHERE singleton AND revision = ?");
        guard.addBindValue(revision_);
        execute(guard);
        if (guard.numRowsAffected() != 1)
            throw std::runtime_error("Справочник изменён в другом окне. Откройте приложение заново.");
        QSqlQuery clear(db_);
        run(clear, "DELETE FROM contacts");
        QSqlQuery insertContact(db_), insertPhone(db_);
        prepare(insertContact, "INSERT INTO contacts(first_name,last_name,middle_name,address,birth_date,email) "
                               "VALUES (?, ?, ?, ?, CAST(NULLIF(?, '') AS date), ?) RETURNING id");
        prepare(insertPhone, "INSERT INTO phones(contact_id,position,kind,number) VALUES (?, ?, ?, ?)");
        for (const auto &c : contacts) {
            insertContact.bindValue(0, QString::fromStdString(c.first));
            insertContact.bindValue(1, QString::fromStdString(c.last));
            insertContact.bindValue(2, QString::fromStdString(c.middle));
            insertContact.bindValue(3, QString::fromStdString(c.address));
            insertContact.bindValue(4, QString::fromStdString(c.birth));
            insertContact.bindValue(5, QString::fromStdString(c.email));
            execute(insertContact);
            if (!insertContact.next())
                throw std::runtime_error("Не удалось получить номер новой записи.");
            const auto id = insertContact.value(0);
            insertContact.finish();
            for (std::size_t i = 0; i < c.phones.size(); ++i) {
                insertPhone.bindValue(0, id);
                insertPhone.bindValue(1, static_cast<int>(i));
                insertPhone.bindValue(2, QString::fromStdString(c.phones[i].type));
                insertPhone.bindValue(3, QString::fromStdString(c.phones[i].number));
                execute(insertPhone);
            }
        }
        const bool committed = db_.commit();
        check(committed, db_.lastError());
        ++revision_;
    } catch (...) {
        db_.rollback();
        throw;
    }
}
