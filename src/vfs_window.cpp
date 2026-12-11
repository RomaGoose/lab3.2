#include "vfs_window.hpp"

#include "workload_generator.hpp"

#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVariant>
#include <QVBoxLayout>

namespace {

const std::filesystem::path project_directory = QString::fromUtf8(VFS_PROJECT_DIR).toStdU16String();

QString display_path(const std::filesystem::path& path) {

    auto relative_path = path.lexically_normal().lexically_relative(project_directory);
    if (!relative_path.empty() && *relative_path.begin() != "..") {
        return QString::fromStdU16String(relative_path.generic_u16string());
    }

    return QString::fromStdU16String(path.u16string());
}

std::expected<std::unique_ptr<virtual_file_system>, vfs_error> make_demo_file_system(
    std::size_t entry_count
) {

    auto demo = std::make_unique<virtual_file_system>();
    auto workload = generate_workload({.entry_count = entry_count, .seed = 42, .sample_limit = 0});
    auto physical_path = project_directory / "this/is/demo";

    for (const auto& entry : workload.entries) {
        auto result = entry.is_directory
            ? demo->create_directory(entry.parent_inode, entry.name)
            : demo->attach_file(entry.parent_inode, entry.name, physical_path);
        if (!result) return std::unexpected(result.error());
    }

    return demo;
}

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
    auto* demo_controls = new QHBoxLayout;
    mode_selector = new QComboBox(content);
    mode_selector->setObjectName("file_system");
    mode_selector->addItem(QStringLiteral("Ручная ВФС"));
    mode_selector->addItem(QStringLiteral("Демонстрационная ВФС"));
    auto* generate_button = new QPushButton(QStringLiteral("Создать демодерево…"), content);
    demo_controls->addWidget(mode_selector, 1);
    demo_controls->addWidget(generate_button);
    layout->addLayout(demo_controls);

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
    add_path_input(layout);

    tree = new QTreeWidget(content);
    tree->setHeaderLabels({QStringLiteral("Виртуальное дерево"), QStringLiteral("Физический путь")});
    tree->setColumnWidth(0, 340);
    tree->setSortingEnabled(true);
    tree->sortItems(0, Qt::AscendingOrder);
    tree->installEventFilter(this);
    layout->addWidget(tree);

    auto* search_panel = new QWidget;
    add_search_widgets(new QVBoxLayout(search_panel));

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(content);
    splitter->addWidget(search_panel);
    setCentralWidget(splitter);

    connect(mode_selector, &QComboBox::currentIndexChanged, this, &vfs_window::switch_file_system);
    connect(generate_button, &QPushButton::clicked, this, &vfs_window::generate_demo_tree);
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
    if (event->type() != QEvent::KeyPress) {
        return QMainWindow::eventFilter(watched, event);
    }

    auto* key_event = static_cast<QKeyEvent*>(event);
    if (handle_path_key(watched, key_event->key())) return true;
    if (watched == results && key_event->key() == Qt::Key_Space) {
        auto* selected = results->currentItem();
        if (selected) open_entry(selected->data(Qt::UserRole).toULongLong());
        return true;
    }
    if (watched != tree) return QMainWindow::eventFilter(watched, event);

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

void vfs_window::switch_file_system(int index) {

    if (index == 1 && !demo_file_system) {
        generate_demo_tree();
        if (!demo_file_system) {
            QSignalBlocker blocker(mode_selector);
            mode_selector->setCurrentIndex(0);
        }

        return;
    }

    show_file_system(index == 0 ? manual_file_system : *demo_file_system);
}

void vfs_window::generate_demo_tree() {

    auto prompt = demo_file_system
        ? QStringLiteral("Число записей (файлы и каталоги). Новое демодерево заменит текущее.")
        : QStringLiteral("Число записей (файлы и каталоги)");
    bool accepted = false;
    auto entry_count = QInputDialog::getInt(
        this, QStringLiteral("Создать демодерево"), prompt, 40, 0, 1'000'000, 1, &accepted
    );
    if (!accepted) return;

    auto result = make_demo_file_system(static_cast<std::size_t>(entry_count));
    if (!result) {
        QMessageBox::warning(
            this, QStringLiteral("Демонстрационная ВФС"),
            QStringLiteral("Не удалось создать демодерево.\n%1").arg(error_message(result.error()))
        );
        return;
    }

    QSignalBlocker blocker(mode_selector);
    mode_selector->setCurrentIndex(1);
    show_file_system(**result);
    demo_file_system = std::move(*result);
}

void vfs_window::show_file_system(virtual_file_system& selected_file_system) {

    clear_search_results();
    tree->clear();
    file_system = &selected_file_system;
    current_directory = virtual_file_system::root_id;
    statusBar()->clearMessage();
    refresh_tree(current_directory);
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

    auto path = file_system->full_path(current_directory);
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

    path_input->clear();
    select_item(selected);
    update_current_path();
}

void vfs_window::add_children(QTreeWidgetItem* parent) {
    auto* children = std::get_if<directory_entries>(&entry(item_id(*parent)).contents);
    if (!children) return;

    children->for_each([&](const std::string& name, inode_id child_id) {
        auto* physical_path = std::get_if<std::filesystem::path>(&entry(child_id).contents);
        auto* child = new QTreeWidgetItem(parent);
        child->setText(0, QString::fromStdString(name));
        child->setIcon(
            0, style()->standardIcon(physical_path ? QStyle::SP_FileIcon : QStyle::SP_DirIcon)
        );
        child->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(child_id));
        if (physical_path) {
            child->setText(1, display_path(*physical_path));
        } else {
            add_children(child);
        }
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

    return file_system->at(id).value().get();
}

void vfs_window::create_directory() {

    auto parent = item_id(*tree->currentItem());
    bool accepted = false;
    auto name = QInputDialog::getText(
        this, QStringLiteral("Создать каталог"), QStringLiteral("Имя каталога"),
        QLineEdit::Normal, {}, &accepted
    );
    if (!accepted) return;

    auto result = file_system->create_directory(parent, name.toStdString());
    if (!result) return show_error(result.error());

    clear_search_results();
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

    auto result = file_system->attach_file(
        parent, name.toStdString(), physical_path.toStdU16String()
    );
    if (!result) return show_error(result.error());

    clear_search_results();
    refresh_tree(*result);
}

void vfs_window::rebind_file() {

    auto* selected = tree->currentItem();
    auto id = item_id(*selected);
    auto physical_path = QFileDialog::getOpenFileName(this, QStringLiteral("Перепривязать файл"));
    if (physical_path.isEmpty()) return;

    auto result = file_system->rebind(id, physical_path.toStdU16String());
    if (!result) return show_error(result.error());

    selected->setText(1, display_path(std::get<std::filesystem::path>(entry(id).contents)));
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

    auto result = file_system->rename(id, name.toStdString());
    if (!result) return show_error(result.error());

    clear_search_results();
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

    auto destination = file_system->resolve(path.toStdString(), current_directory);
    if (!destination) return show_error(destination.error());

    auto result = file_system->move(id, *destination);
    if (!result) return show_error(result.error());

    clear_search_results();
    refresh_tree(id);
    auto destination_path = QString::fromStdString(file_system->full_path(*destination).value());
    statusBar()->showMessage(QStringLiteral("Запись перенесена в «%1».").arg(destination_path), 4000);
}

void vfs_window::remove_entry() {

    auto id = item_id(*tree->currentItem());
    const auto& selected = entry(id);
    auto parent = selected.parent;
    auto* children = std::get_if<directory_entries>(&selected.contents);
    if (children && children->size() != 0) {
        auto path = QString::fromStdString(file_system->full_path(id).value());
        auto confirmed = QMessageBox::question(
            this, QStringLiteral("Удалить каталог"),
            QStringLiteral("Удалить каталог «%1» и все его виртуальные записи?").arg(path),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No
        );
        if (confirmed != QMessageBox::Yes) return;
    }

    auto result = file_system->remove(id);
    if (!result) return show_error(result.error());
    if (!file_system->at(current_directory)) current_directory = parent;

    clear_search_results();
    refresh_tree(parent);
}

void vfs_window::show_error(vfs_error error) {

    QMessageBox::warning(this, QStringLiteral("Ошибка ВФС"), error_message(error));
    tree->setFocus();
}
