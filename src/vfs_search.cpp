#include "vfs_window.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QStyle>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

class vfs_window::path_field : public QLineEdit {
    private:
        vfs_window& window;
        QMenu completions;
        bool directories_only;

    public:
        path_field(vfs_window& window, bool directories_only);

    private:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void complete_path();
};

vfs_window::path_field::path_field(vfs_window& window, bool directories_only)
    : window(window), completions(this), directories_only(directories_only) {

    setClearButtonEnabled(true);
    installEventFilter(this);
    completions.installEventFilter(this);
    connect(&completions, &QMenu::triggered, this, [this](QAction* action) {

        setText(action->data().toString());
    });
}

void vfs_window::path_field::complete_path() {

    auto matches = window.file_system->complete_path(text().toStdString(), window.current_directory);
    if (!matches) return window.show_error(matches.error());

    auto end = matches->end();
    if (directories_only) {
        end = std::remove_if(matches->begin(), end, [](const auto& path) {

            return !path.ends_with('/');
        });
    }

    if (matches->begin() == end) {
        auto message = directories_only ? QStringLiteral("Нет подходящих каталогов.")
                                        : QStringLiteral("Нет подходящих записей.");
        QToolTip::showText(mapToGlobal(rect().bottomLeft()), message, this);
        return;
    }
    if (matches->begin() + 1 == end) {
        setText(QString::fromStdString((*matches)[0]));
        return;
    }

    std::sort(matches->begin(), end);
    completions.clear();
    for (auto it = matches->begin(); it != end; ++it) {
        auto path = QString::fromStdString(*it);
        auto label = path;
        auto* action = completions.addAction(label.replace('&', "&&"));
        action->setData(path);
    }

    completions.popup(mapToGlobal(rect().bottomLeft()));
    completions.setActiveAction(completions.actions().first());
}

bool vfs_window::path_field::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::KeyPress) return false;

    auto key = static_cast<QKeyEvent*>(event)->key();
    if (watched == this && key == Qt::Key_Tab) {
        complete_path();
        return true;
    }
    if (watched != &completions) return false;

    if (key == Qt::Key_Tab) {
        auto actions = completions.actions();
        auto next = (actions.indexOf(completions.activeAction()) + 1) % actions.size();
        completions.setActiveAction(actions[next]);
        return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Right) {
        auto* action = completions.activeAction();
        completions.close();
        if (action) action->trigger();
        return true;
    }

    return false;
}

void vfs_window::add_path_input(QVBoxLayout* layout) {

    auto* row = new QHBoxLayout;
    auto* up = new QPushButton(style()->standardIcon(QStyle::SP_ArrowUp), QStringLiteral("Вверх"));
    path_input = new path_field(*this, false);
    path_input->setObjectName("virtual_path");
    path_input->setPlaceholderText(QStringLiteral("Виртуальный путь · Tab для дополнения"));
    auto* go = new QPushButton(QStringLiteral("Перейти"));
    up->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
    go->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
    row->addWidget(up);
    row->addWidget(path_input, 1);
    row->addWidget(go);
    layout->addLayout(row);

    connect(up, &QPushButton::clicked, this, &vfs_window::go_to_parent);
    connect(go, &QPushButton::clicked, path_input, &QLineEdit::returnPressed);
    connect(path_input, &QLineEdit::returnPressed, this, [this] {

        auto id = file_system->resolve(path_input->text().toStdString(), current_directory);
        if (!id) return show_error(id.error());

        open_entry(*id);
    });
}

void vfs_window::move_entry() {

    auto id = item_id(*tree->currentItem());
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Перенести"));
    auto* layout = new QVBoxLayout(&dialog);
    auto name = QString::fromStdString(entry(id).name);
    auto* label = new QLabel(QStringLiteral("Куда перенести «%1»?").arg(name));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    auto* destination = new path_field(*this, true);
    destination->setMinimumHeight(30);
    destination->setPlaceholderText(QStringLiteral("Путь от / или текущего каталога · Tab для дополнения"));
    label->setBuddy(destination);
    auto* buttons = new QDialogButtonBox;
    auto* move = buttons->addButton(QStringLiteral("Перенести"), QDialogButtonBox::AcceptRole);
    move->setDefault(true);
    buttons->addButton(QStringLiteral("Отмена"), QDialogButtonBox::RejectRole);

    layout->addWidget(label);
    layout->addWidget(destination);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(480, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted) return;

    auto target = file_system->resolve(destination->text().toStdString(), current_directory);
    if (!target) return show_error(target.error());

    move_to_directory(id, *target);
}

void vfs_window::add_search_widgets(QVBoxLayout* layout) {

    auto* heading = new QHBoxLayout;
    auto* title = new QLabel(QStringLiteral("Поиск по индексу"));
    title->setObjectName("search_title");
    heading->addWidget(title);
    heading->addStretch();
    search_status = new QLabel;
    heading->addWidget(search_status);
    layout->addLayout(heading);

    auto* row = new QHBoxLayout;
    index_selector = new QComboBox;
    index_selector->setObjectName("search_index");
    index_selector->setToolTip(QStringLiteral("Индекс поиска"));
    index_selector->addItems({"AVL", QStringLiteral("Хеш-таблица")});
    search_mode = new QComboBox;
    search_mode->setObjectName("search_mode");
    search_mode->setToolTip(QStringLiteral("Для точного поиска каталога добавьте / в конце имени"));
    search_mode->addItems({QStringLiteral("Точное имя"), QStringLiteral("Префикс")});
    search_query = new QLineEdit;
    search_query->setObjectName("search_query");
    search_query->setPlaceholderText(QStringLiteral("Имя для поиска по всей ВФС · Enter"));
    search_query->setClearButtonEnabled(true);
    auto* search = new QPushButton(QStringLiteral("Найти"));
    search->setObjectName("search_button");
    row->addWidget(search_query, 1);
    row->addWidget(index_selector);
    row->addWidget(search_mode);
    row->addWidget(search);
    layout->addLayout(row);

    results = new QListWidget;
    results->setUniformItemSizes(true);
    results->setAlternatingRowColors(true);
    results->installEventFilter(this);
    layout->addWidget(results);
    connect(search, &QPushButton::clicked, this, &vfs_window::run_search);
    connect(results, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {

        open_entry(item->data(Qt::UserRole).toULongLong());
    });
    connect(search_query, &QLineEdit::returnPressed, this, &vfs_window::run_search);
    connect(search_query, &QLineEdit::textChanged, this, &vfs_window::clear_search_results);
    connect(index_selector, &QComboBox::currentIndexChanged, this, &vfs_window::clear_search_results);
    connect(search_mode, &QComboBox::currentIndexChanged, this, &vfs_window::clear_search_results);
}

void vfs_window::clear_search_results() {

    results->clear();
    search_status->clear();
}

void vfs_window::run_search() {

    clear_search_results();
    auto query = search_query->text().toStdString();
    if (query.empty()) {
        search_status->setText(QStringLiteral("Введите имя для поиска."));
        return;
    }

    auto exact = search_mode->currentIndex() == 0;
    auto find = [&](const auto& index) {
        return exact ? index.find_exact(query) : index.find_prefix(query);
    };
    QElapsedTimer timer;
    timer.start();
    auto matches = index_selector->currentIndex() == 0
        ? find(file_system->avl_index()) : find(file_system->hash_index());
    auto elapsed_ns = timer.nsecsElapsed();

    array_sequence<std::pair<std::string, inode_id>> paths(matches.size());
    for (std::size_t i = 0; i < matches.size(); ++i) {
        paths[i] = {file_system->full_path(matches[i]).value(), matches[i]};
    }

    std::sort(paths.begin(), paths.end());
    for (const auto& [path, id] : paths) {
        auto* item = new QListWidgetItem(QString::fromStdString(path), results);
        item->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(id));
    }

    auto elapsed_text = elapsed_ns >= 10'000
        ? QStringLiteral("%1 мкс").arg(elapsed_ns / 1'000.0, 0, 'f', 2)
        : QStringLiteral("%1 нс").arg(elapsed_ns);
    search_status->setText(QStringLiteral("Найдено: %1 · Поиск: %2")
        .arg(matches.size()).arg(elapsed_text));
    if (matches.size() == 0) return;

    results->setCurrentRow(0);
    results->setFocus();
}

void vfs_window::open_entry(inode_id id) {

    const auto& selected = entry(id);
    current_directory = std::holds_alternative<directory_entries>(selected.contents)
        ? id : selected.parent;
    refresh_tree(id);
    tree->topLevelItem(0)->setExpanded(true);
}
