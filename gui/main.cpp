#include "phonebook.h"
#include "postgresstorage.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>
#include <array>
#include <stdexcept>

namespace {
constexpr int fieldCount = 7;

const QStringList labels = {"Фамилия", "Имя", "Отчество", "Адрес", "Дата рождения", "Email", "Телефоны"};
const QStringList types = {"Рабочий", "Домашний", "Служебный"};

class ContactDialog final : public QDialog {
public:
    explicit ContactDialog(QWidget *parent, const Contact &contact = {})
        : QDialog(parent)
    {
        setWindowTitle("Контакт");
        resize(620, 450);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout;
        layout->addLayout(form);
        for (int i = 0; i < fieldCount - 1; ++i) {
            fields_[i] = new QLineEdit(QString::fromStdString(value(contact, static_cast<Field>(i))));
            const bool required = i < 2 || i == 5;
            form->addRow(labels[i] + (required ? " *" : ""), fields_[i]);
        }
        fields_[4]->setPlaceholderText("ГГГГ-ММ-ДД");
        layout->addWidget(new QLabel("Телефоны *"));
        phones_ = new QTableWidget(0, 2);
        phones_->setHorizontalHeaderLabels({"Тип", "Номер"});
        phones_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        phones_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        phones_->setSelectionBehavior(QAbstractItemView::SelectRows);
        phones_->setSelectionMode(QAbstractItemView::SingleSelection);
        layout->addWidget(phones_);
        auto *row = new QHBoxLayout;
        auto *add = new QPushButton("Добавить номер");
        auto *remove = new QPushButton("Удалить номер");
        row->addWidget(add);
        row->addWidget(remove);
        row->addStretch();
        layout->addLayout(row);
        connect(add, &QPushButton::clicked, this, [this] { addPhone({}); });
        connect(remove, &QPushButton::clicked, this, [this] {
            if (phones_->currentRow() >= 0)
                phones_->removeRow(phones_->currentRow());
        });
        if (contact.phones.empty())
            addPhone({});
        else
            for (const auto &p : contact.phones)
                addPhone(p);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Save)->setText("Сохранить");
        buttons->button(QDialogButtonBox::Cancel)->setText("Отмена");
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            auto field = [this](int i) { return fields_[i]->text().trimmed().toStdString(); };
            Contact contact{field(1), field(0), field(2), field(3), field(4), field(5), {}};
            for (int i = 0; i < phones_->rowCount(); ++i) {
                auto *kind = static_cast<QComboBox *>(phones_->cellWidget(i, 0));
                auto *number = static_cast<QLineEdit *>(phones_->cellWidget(i, 1));
                contact.phones.push_back({kind->currentText().toStdString(), number->text().trimmed().toStdString()});
            }
            try {
                validate(contact);
                result = std::move(contact);
                accept();
            } catch (const std::exception &error) {
                QMessageBox::warning(this, "Проверьте контакт", QString::fromUtf8(error.what()));
            }
        });
    }

    Contact result;

private:
    void addPhone(const Phone &p)
    {
        const int row = phones_->rowCount();
        phones_->insertRow(row);
        auto *kind = new QComboBox;
        kind->addItems(types);
        if (!p.type.empty())
            kind->setCurrentText(QString::fromStdString(p.type));
        auto *number = new QLineEdit(QString::fromStdString(p.number));
        number->setPlaceholderText("+7(812)123-45-67");
        phones_->setCellWidget(row, 0, kind);
        phones_->setCellWidget(row, 1, number);
        phones_->setCurrentCell(row, 1);
    }

    std::array<QLineEdit *, fieldCount - 1> fields_{};
    QTableWidget *phones_ = nullptr;
};

class SortableItem final : public QTableWidgetItem {
public:
    using QTableWidgetItem::QTableWidgetItem;
    bool operator<(const QTableWidgetItem &other) const override
    {
        return QString::localeAwareCompare(text().toCaseFolded(), other.text().toCaseFolded()) < 0;
    }
};

class Window final : public QWidget {
public:
    Window(std::unique_ptr<Storage> storage, const QString &backend) : book_(std::move(storage))
    {
        setWindowTitle("Телефонный справочник");
        resize(1100, 600);
        auto *layout = new QVBoxLayout(this);
        auto *actions = new QHBoxLayout;
        auto *add = new QPushButton("Добавить");
        edit_ = new QPushButton("Изменить");
        remove_ = new QPushButton("Удалить");
        actions->addWidget(add);
        actions->addWidget(edit_);
        actions->addWidget(remove_);
        actions->addStretch();
        actions->addWidget(new QLabel("Хранилище: " + backend));
        layout->addLayout(actions);
        auto *search = new QGridLayout;
        for (int i = 0; i < fieldCount; ++i) {
            filters_[i] = new QLineEdit;
            filters_[i]->setPlaceholderText(labels[i]);
            filters_[i]->setAccessibleName(labels[i]);
            filters_[i]->setClearButtonEnabled(true);
            search->addWidget(filters_[i], 0, i);
            connect(filters_[i], &QLineEdit::textChanged, this, [this] { refresh(); });
        }
        layout->addWidget(new QLabel("Поиск по полям"));
        layout->addLayout(search);
        table_ = new QTableWidget(0, fieldCount);
        table_->setHorizontalHeaderLabels(labels);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setAlternatingRowColors(true);
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        table_->horizontalHeader()->setDefaultSectionSize(135);
        table_->horizontalHeader()->setStretchLastSection(true);
        table_->setSortingEnabled(true);
        table_->sortItems(0, Qt::AscendingOrder);
        layout->addWidget(table_);
        count_ = new QLabel;
        layout->addWidget(count_);
        connect(add, &QPushButton::clicked, this, [this] { editContact(false); });
        connect(edit_, &QPushButton::clicked, this, [this] { editContact(true); });
        connect(table_, &QTableWidget::cellDoubleClicked, this, [this] { editContact(true); });
        connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { updateActions(); });
        connect(remove_, &QPushButton::clicked, this, [this] {
            const auto *item = selected();
            if (!item)
                return;
            const auto index = item->data(Qt::UserRole).toULongLong();
            const auto &contact = book_.contacts().at(index);
            const auto name = QString::fromStdString(contact.first + " " + contact.last);
            if (QMessageBox::question(this, "Удаление контакта", "Удалить контакт «" + name + "»?",
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                change([&] { book_.remove(index); });
        });
        refresh();
    }

private:
    QTableWidgetItem *selected() const
    {
        const auto items = table_->selectedItems();
        return items.isEmpty() ? nullptr : table_->item(items.first()->row(), 0);
    }

    void updateActions()
    {
        edit_->setEnabled(selected() != nullptr);
        remove_->setEnabled(selected() != nullptr);
    }

    template<class Operation>
    void change(Operation operation)
    {
        try {
            operation();
            refresh();
        } catch (const std::exception &error) {
            QMessageBox::critical(this, "Ошибка сохранения", QString::fromUtf8(error.what()));
        }
    }

    void editContact(bool editing)
    {
        const auto *item = selected();
        if (editing && !item)
            return;
        const auto index = editing ? item->data(Qt::UserRole).toULongLong() : 0;
        ContactDialog dialog(this, editing ? book_.contacts().at(index) : Contact{});
        while (dialog.exec() == QDialog::Accepted) {
            try {
                if (editing)
                    book_.update(index, dialog.result);
                else
                    book_.add(dialog.result);
                refresh();
                return;
            } catch (const std::exception &error) {
                QMessageBox::critical(this, "Ошибка сохранения", QString::fromUtf8(error.what()));
            }
        }
    }

    void refresh()
    {
        table_->setSortingEnabled(false);
        table_->setRowCount(0);
        const auto &contacts = book_.contacts();
        for (std::size_t index = 0; index < contacts.size(); ++index) {
            std::array<QString, fieldCount> cells;
            bool matches = true;
            for (int i = 0; i < fieldCount; ++i) {
                cells[i] = QString::fromStdString(value(contacts[index], static_cast<Field>(i)));
                const auto filter = filters_[i]->text().trimmed();
                matches = matches && (filter.isEmpty() || cells[i].contains(filter, Qt::CaseInsensitive));
            }
            if (!matches)
                continue;
            const int row = table_->rowCount();
            table_->insertRow(row);
            for (int i = 0; i < fieldCount; ++i) {
                auto *item = new SortableItem(cells[i]);
                item->setData(Qt::UserRole, static_cast<qulonglong>(index));
                item->setToolTip(cells[i]);
                table_->setItem(row, i, item);
            }
        }
        table_->setSortingEnabled(true);
        count_->setText(QString("Показано %1 из %2").arg(table_->rowCount()).arg(static_cast<qulonglong>(contacts.size())));
        updateActions();
    }

    PhoneBook book_;
    std::array<QLineEdit *, fieldCount> filters_{};
    QTableWidget *table_;
    QPushButton *edit_;
    QPushButton *remove_;
    QLabel *count_;
};
}

int main(int argc, char **argv)
{
#if defined(Q_OS_MACOS) && QT_VERSION < QT_VERSION_CHECK(5, 15, 0)

    if (!qEnvironmentVariableIsSet("QT_MAC_WANTS_LAYER"))
        qputenv("QT_MAC_WANTS_LAYER", "1");
#endif
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::Russian, QLocale::Russia));
    try {
        const auto args = app.arguments();
        QString defaultConfig = QDir::current().filePath("phonebook.ini");
#ifdef PHONEBOOK_LOCAL_CONFIG
        if (QFileInfo::exists(PHONEBOOK_LOCAL_CONFIG))
            defaultConfig = PHONEBOOK_LOCAL_CONFIG;
#endif
        const QFileInfo config(args.size() > 1 ? args.at(1) : defaultConfig);
        if (args.size() > 1 && !config.isReadable())
            throw std::runtime_error("Не удалось открыть указанный файл настроек.");
        QSettings settings(config.absoluteFilePath(), QSettings::IniFormat);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        settings.setIniCodec("UTF-8");
#endif
        const auto backend = settings.value("storage/backend", "file").toString();
        std::unique_ptr<Storage> storage;
        QString label;
        if (backend == "postgres") {
            const auto plugins = config.dir().filePath("plugins");
            if (QDir(plugins).exists())
                QApplication::addLibraryPath(plugins);
            storage = std::make_unique<PostgresStorage>(settings);
            label = "PostgreSQL";
        } else if (backend == "file") {
            const auto path = QDir(config.absolutePath()).absoluteFilePath(settings.value("storage/path", "contacts.txt").toString());
            storage = std::make_unique<FileStorage>(path.toStdString());
            label = "Файл";
        } else {
            throw std::runtime_error("В storage/backend укажите file или postgres.");
        }
        if (settings.status() != QSettings::NoError)
            throw std::runtime_error("Ошибка чтения файла настроек.");
        Window window(std::move(storage), label);
        window.show();
        return app.exec();
    } catch (const std::exception &error) {
        QMessageBox::critical(nullptr, "Телефонный справочник", QString::fromUtf8(error.what()));
        return 1;
    }
}
