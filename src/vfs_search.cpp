#include "vfs_window.hpp"

#include <QComboBox>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QStatusBar>
#include <QVBoxLayout>

#include <algorithm>

void vfs_window::add_path_input(QVBoxLayout* layout) {

    path_input = new QLineEdit;
    path_input->setObjectName("virtual_path");
    path_input->setPlaceholderText(QStringLiteral("Виртуальный путь · Tab дополнить · Enter перейти"));
    layout->addWidget(path_input);
    completions = new QMenu(path_input);
    completions->installEventFilter(this);
    path_input->installEventFilter(this);

    connect(completions, &QMenu::triggered, this, [this](QAction* action) {
        path_input->setText(action->data().toString());
    });
    connect(path_input, &QLineEdit::returnPressed, this, [this] {
        auto id = file_system->resolve(path_input->text().toStdString(), current_directory);
        if (!id) return show_error(id.error());

        open_entry(*id);
    });
}

void vfs_window::complete_path() {

    auto matches = file_system->complete_path(path_input->text().toStdString(), current_directory);
    if (!matches) return show_error(matches.error());
    if (matches->size() == 0) {
        statusBar()->showMessage(QStringLiteral("Нет подходящих записей в каталоге."), 4000);
        return;
    }
    if (matches->size() == 1) {
        path_input->setText(QString::fromStdString((*matches)[0]));
        return;
    }

    std::sort(matches->begin(), matches->end());
    completions->clear();
    for (const auto& match : *matches) {
        auto path = QString::fromStdString(match);
        auto label = path;
        auto* action = completions->addAction(label.replace('&', "&&"));
        action->setData(path);
    }

    completions->popup(path_input->mapToGlobal(path_input->rect().bottomLeft()));
    completions->setActiveAction(completions->actions().first());
}

bool vfs_window::handle_path_key(QObject* watched, int key) {
    if (watched == path_input && key == Qt::Key_Tab) {
        complete_path();
        return true;
    }
    if (watched != completions) return false;

    if (key == Qt::Key_Tab) {
        auto actions = completions->actions();
        auto next = (actions.indexOf(completions->activeAction()) + 1) % actions.size();
        completions->setActiveAction(actions[next]);
        return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Right) {
        auto* action = completions->activeAction();
        if (action) path_input->setText(action->data().toString());
        completions->close();
        return true;
    }

    return false;
}

void vfs_window::add_search_widgets(QVBoxLayout* layout) {

    auto* row = new QHBoxLayout;
    index_selector = new QComboBox;
    index_selector->setObjectName("search_index");
    index_selector->addItems({"AVL", QStringLiteral("Хеш-таблица")});
    search_mode = new QComboBox;
    search_mode->setObjectName("search_mode");
    search_mode->addItems({QStringLiteral("Точное имя"), QStringLiteral("Префикс")});
    search_query = new QLineEdit;
    search_query->setObjectName("search_query");
    search_query->setPlaceholderText(QStringLiteral("Имя для поиска по всей ВФС · Enter"));
    row->addWidget(index_selector);
    row->addWidget(search_mode);
    row->addWidget(search_query);
    layout->addLayout(row);

    search_status = new QLabel;
    layout->addWidget(search_status);
    results = new QListWidget;
    results->installEventFilter(this);
    layout->addWidget(results);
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
}
