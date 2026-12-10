#include "vfs_window.hpp"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QStatusBar>
#include <QStyle>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVariant>
#include <QVBoxLayout>

namespace {

QString error_message(vfs_error error) {

    switch (error) {
    case vfs_error::invalid_name:
        return QStringLiteral("Имя не должно быть пустым, содержать «/» или совпадать с «.» или «..».");
    case vfs_error::name_taken:
        return QStringLiteral("В этом каталоге уже есть запись с таким именем.");
    case vfs_error::unknown_inode:
        return QStringLiteral("Запись не найдена.");
    case vfs_error::stale_inode:
        return QStringLiteral("Запись уже удалена.");
    case vfs_error::root_protected:
        return QStringLiteral("Корневой каталог нельзя изменить этой командой.");
    case vfs_error::not_a_directory:
        return QStringLiteral("Указанная запись не является каталогом.");
    case vfs_error::not_a_file:
        return QStringLiteral("Указанная запись не является файлом.");
    case vfs_error::directory_cycle:
        return QStringLiteral("Каталог нельзя перенести в себя или в один из его подкаталогов.");
    case vfs_error::path_not_found:
        return QStringLiteral("Указанный виртуальный путь не найден.");
    case vfs_error::invalid_physical_file:
        return QStringLiteral("Выберите существующий обычный файл.");
    }

    return QStringLiteral("Неизвестная ошибка ВФС.");
}

}

vfs_window::vfs_window() {

    setWindowTitle(QStringLiteral("Виртуальная файловая система"));
    resize(960, 540);

    auto* content = new QWidget(this);
    auto* layout = new QVBoxLayout(content);
    auto* actions = new QHBoxLayout;
    create_button = new QPushButton(QStringLiteral("Создать каталог"), content);
    attach_button = new QPushButton(QStringLiteral("Прикрепить файл"), content);
    rebind_button = new QPushButton(QStringLiteral("Перепривязать файл"), content);
    rename_button = new QPushButton(QStringLiteral("Переименовать"), content);
    move_button = new QPushButton(QStringLiteral("Перенести"), content);
    remove_button = new QPushButton(QStringLiteral("Удалить"), content);
    actions->addWidget(create_button);
    actions->addWidget(attach_button);
    actions->addWidget(rebind_button);
    actions->addWidget(rename_button);
    actions->addWidget(move_button);
    actions->addWidget(remove_button);
    layout->addLayout(actions);

    current_path = new QLabel(content);
    current_path->setTextFormat(Qt::PlainText);
    current_path->setWordWrap(true);
    layout->addWidget(current_path);

    tree = new QTreeWidget(content);
    tree->setHeaderLabel(QStringLiteral("Виртуальное дерево"));
    tree->setSortingEnabled(true);
    tree->sortItems(0, Qt::AscendingOrder);
    tree->installEventFilter(this);
    layout->addWidget(tree);
    setCentralWidget(content);

    connect(create_button, &QPushButton::clicked, this, &vfs_window::create_directory);
    connect(attach_button, &QPushButton::clicked, this, &vfs_window::attach_file);
    connect(rebind_button, &QPushButton::clicked, this, &vfs_window::rebind_file);
    connect(rename_button, &QPushButton::clicked, this, &vfs_window::rename_entry);
    connect(move_button, &QPushButton::clicked, this, &vfs_window::move_entry);
    connect(remove_button, &QPushButton::clicked, this, &vfs_window::remove_entry);
    connect(tree, &QTreeWidget::currentItemChanged, this, &vfs_window::update_actions);

    refresh_tree(current_directory);
}

bool vfs_window::eventFilter(QObject* watched, QEvent* event) {
    if (watched != tree || event->type() != QEvent::KeyPress) {
        return QMainWindow::eventFilter(watched, event);
    }

    auto* key_event = static_cast<QKeyEvent*>(event);
    switch (key_event->key()) {
    case Qt::Key_Space:
        if (auto* selected = tree->currentItem()) {
            if (std::holds_alternative<directory_entries>(entry(item_id(*selected)).contents)) {
                selected->setExpanded(!selected->isExpanded());
            }
        }
        return true;
    case Qt::Key_Right:
        enter_selected_directory();
        return true;
    case Qt::Key_Left:
        go_to_parent();
        return true;
    default:
        return QMainWindow::eventFilter(watched, event);
    }
}

void vfs_window::enter_selected_directory() {
    auto* selected = tree->currentItem();
    if (!selected) return;

    auto id = item_id(*selected);
    if (!std::holds_alternative<directory_entries>(entry(id).contents)) return;

    selected->setExpanded(true);
    if (id == current_directory) return;

    current_directory = id;
    refresh_tree(id);
}

void vfs_window::go_to_parent() {
    if (current_directory == virtual_file_system::root_id) return;

    auto previous_directory = current_directory;
    current_directory = entry(previous_directory).parent;
    refresh_tree(previous_directory);
}

void vfs_window::update_current_path() {

    auto path = file_system.full_path(current_directory);
    current_path->setText(
        QStringLiteral("Текущий каталог — %1").arg(QString::fromStdString(path.value()))
    );
}

void vfs_window::update_actions() {

    auto* selected = tree->currentItem();
    auto directory = selected && std::holds_alternative<directory_entries>(
        entry(item_id(*selected)).contents
    );
    auto editable = selected && item_id(*selected) != virtual_file_system::root_id;
    create_button->setEnabled(directory);
    attach_button->setEnabled(directory);
    rename_button->setEnabled(editable);
    move_button->setEnabled(editable);
    remove_button->setEnabled(editable);
    rebind_button->setEnabled(editable && !directory);
}

void vfs_window::refresh_tree(inode_id selection) {

    QSet<inode_id> expanded;
    for (QTreeWidgetItemIterator item(tree); *item; ++item) {
        if ((*item)->isExpanded()) expanded.insert(item_id(**item));
    }
    auto* previous_root = tree->topLevelItem(0);
    auto changed_directory = !previous_root || item_id(*previous_root) != current_directory;
    tree->clear();

    auto* root = new QTreeWidgetItem(tree);
    auto name = current_directory == virtual_file_system::root_id
        ? QStringLiteral("/")
        : QString::fromStdString(entry(current_directory).name);
    root->setText(0, name);
    root->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
    root->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(current_directory));
    add_children(root);
    if (changed_directory) root->setExpanded(true);

    auto* selected = root;
    for (QTreeWidgetItemIterator item(tree); *item; ++item) {
        auto id = item_id(**item);
        if (expanded.contains(id)) (*item)->setExpanded(true);
        if (id == selection) selected = *item;
    }

    select_item(selected);
    update_current_path();
}

void vfs_window::add_children(QTreeWidgetItem* parent) {
    auto* children = std::get_if<directory_entries>(&entry(item_id(*parent)).contents);
    if (!children) return;

    children->for_each([&](const std::string& name, inode_id child_id) {
        auto directory = std::holds_alternative<directory_entries>(entry(child_id).contents);
        auto* child = new QTreeWidgetItem(parent);
        child->setText(0, QString::fromStdString(name));
        child->setIcon(0, style()->standardIcon(directory ? QStyle::SP_DirIcon : QStyle::SP_FileIcon));
        child->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(child_id));
        if (directory) add_children(child);
    });
}

void vfs_window::select_item(QTreeWidgetItem* item) {

    for (auto* ancestor = item->parent(); ancestor; ancestor = ancestor->parent()) {
        ancestor->setExpanded(true);
    }
    tree->setCurrentItem(item);
    tree->scrollToItem(item);
    tree->setFocus();
}

inode_id vfs_window::item_id(const QTreeWidgetItem& item) {

    return item.data(0, Qt::UserRole).toULongLong();
}

const inode& vfs_window::entry(inode_id id) const {

    return file_system.at(id).value().get();
}

void vfs_window::create_directory() {

    auto parent = item_id(*tree->currentItem());
    bool accepted = false;
    auto name = QInputDialog::getText(
        this, QStringLiteral("Создать каталог"), QStringLiteral("Имя каталога"),
        QLineEdit::Normal, {}, &accepted
    );
    if (!accepted) return;

    auto result = file_system.create_directory(parent, name.toStdString());
    if (!result) return show_error(result.error());

    refresh_tree(*result);
}

void vfs_window::attach_file() {

    auto parent = item_id(*tree->currentItem());
    auto physical_path = QFileDialog::getOpenFileName(this, QStringLiteral("Прикрепить файл"));
    if (physical_path.isEmpty()) return;

    bool accepted = false;
    auto name = QInputDialog::getText(
        this, QStringLiteral("Прикрепить файл"), QStringLiteral("Имя в ВФС"),
        QLineEdit::Normal, QFileInfo(physical_path).fileName(), &accepted
    );
    if (!accepted) return;

    auto result = file_system.attach_file(
        parent, name.toStdString(), physical_path.toStdU16String()
    );
    if (!result) return show_error(result.error());

    refresh_tree(*result);
}

void vfs_window::rebind_file() {

    auto id = item_id(*tree->currentItem());
    auto physical_path = QFileDialog::getOpenFileName(this, QStringLiteral("Перепривязать файл"));
    if (physical_path.isEmpty()) return;

    auto result = file_system.rebind(id, physical_path.toStdU16String());
    if (!result) return show_error(result.error());

    statusBar()->showMessage(QStringLiteral("Файл перепривязан."), 4000);
    tree->setFocus();
}

void vfs_window::rename_entry() {

    auto id = item_id(*tree->currentItem());
    bool accepted = false;
    auto name = QInputDialog::getText(
        this, QStringLiteral("Переименовать"), QStringLiteral("Новое имя"),
        QLineEdit::Normal, QString::fromStdString(entry(id).name), &accepted
    );
    if (!accepted) return;

    auto result = file_system.rename(id, name.toStdString());
    if (!result) return show_error(result.error());

    refresh_tree(id);
}

void vfs_window::move_entry() {

    auto id = item_id(*tree->currentItem());
    bool accepted = false;
    auto path = QInputDialog::getText(
        this, QStringLiteral("Перенести"),
        QStringLiteral("Путь к каталогу назначения (от / или от текущего каталога)"),
        QLineEdit::Normal, QStringLiteral("."), &accepted
    );
    if (!accepted) return;

    auto destination = file_system.resolve(path.toStdString(), current_directory);
    if (!destination) return show_error(destination.error());

    auto result = file_system.move(id, *destination);
    if (!result) return show_error(result.error());

    refresh_tree(id);
    auto destination_path = QString::fromStdString(file_system.full_path(*destination).value());
    statusBar()->showMessage(QStringLiteral("Запись перенесена в «%1».").arg(destination_path), 4000);
}

void vfs_window::remove_entry() {

    auto id = item_id(*tree->currentItem());
    const auto& selected = entry(id);
    auto parent = selected.parent;
    auto* children = std::get_if<directory_entries>(&selected.contents);
    if (children && children->size() != 0) {
        auto path = QString::fromStdString(file_system.full_path(id).value());
        auto confirmed = QMessageBox::question(
            this, QStringLiteral("Удалить каталог"),
            QStringLiteral("Удалить каталог «%1» и все его виртуальные записи?").arg(path),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No
        );
        if (confirmed != QMessageBox::Yes) return;
    }

    auto result = file_system.remove(id);
    if (!result) return show_error(result.error());
    if (!file_system.at(current_directory)) current_directory = parent;

    refresh_tree(parent);
}

void vfs_window::show_error(vfs_error error) {

    QMessageBox::warning(this, QStringLiteral("Ошибка ВФС"), error_message(error));
    tree->setFocus();
}
