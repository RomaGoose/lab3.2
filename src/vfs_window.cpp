#include "vfs_window.hpp"

#include "workload_generator.hpp"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QDrag>
#include <QDragEnterEvent>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPersistentModelIndex>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringDecoder>
#include <QStatusBar>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVariant>
#include <QVBoxLayout>

#include <algorithm>

namespace {

const std::filesystem::path project_directory = QString::fromUtf8(VFS_PROJECT_DIR).toStdU16String();

class file_row_delegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

    private:
        void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {

            QStyledItemDelegate::initStyleOption(option, index);
            if (index.data(Qt::ForegroundRole).isValid()) {
                option->palette.setBrush(QPalette::HighlightedText, option->palette.brush(QPalette::Text));
            }
        }
};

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

QString open_linked_file(QFile& file) {

    QFileInfo info(file);
    if (!info.exists()) return QStringLiteral("Файл недоступен. Физический файл не найден.");
    if (!info.isFile()) return QStringLiteral("Файл недоступен. По этому пути нет обычного файла.");
    if (!file.open(QIODevice::ReadOnly)) {
        return QStringLiteral("Файл недоступен. %1").arg(file.errorString());
    }

    return {};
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
        return QStringLiteral("Каталог нельзя перенести или скопировать в себя или в свой подкаталог.");
    case vfs_error::path_not_found:
        return QStringLiteral("Указанный виртуальный путь не найден.");
    case vfs_error::invalid_physical_file:
        return QStringLiteral("Выберите существующий обычный файл.");
    }

    return QStringLiteral("Неизвестная ошибка ВФС.");
}

}

class vfs_window::file_tree : public QTreeWidget {
    private:
        vfs_window& window;
        QPersistentModelIndex drag_source;
        std::optional<inode_id> drop_destination;

    public:
        file_tree(vfs_window& window, QWidget* parent);

    private:
        void startDrag(Qt::DropActions actions) override;
        void dragEnterEvent(QDragEnterEvent* event) override;
        void dragMoveEvent(QDragMoveEvent* event) override;
        void dropEvent(QDropEvent* event) override;

        QTreeWidgetItem* destination_item(const QDropEvent& event) const;
};

vfs_window::file_tree::file_tree(vfs_window& window, QWidget* parent)
    : QTreeWidget(parent), window(window) {

    setDragDropMode(QAbstractItemView::DragDrop);
}

void vfs_window::file_tree::startDrag(Qt::DropActions) {

    auto* source = currentItem();
    if (!source || !(source->flags() & Qt::ItemIsDragEnabled)) return;

    auto id = item_id(*source);
    drag_source = indexFromItem(source);
    drop_destination.reset();
    auto* drag = new QDrag(this);
    auto* mime = new QMimeData;
    mime->setData(QStringLiteral("application/x-vfs-entry"), {});
    drag->setMimeData(mime);
    auto icon_size = style()->pixelMetric(QStyle::PM_SmallIconSize);
    drag->setPixmap(source->icon(0).pixmap(icon_size));
    auto action = drag->exec(Qt::MoveAction);
    drag_source = QModelIndex{};

    if (action == Qt::MoveAction && drop_destination) {
        window.move_to_directory(id, *drop_destination);
    }
}

void vfs_window::file_tree::dragEnterEvent(QDragEnterEvent* event) {

    event->setAccepted(event->source() == this && drag_source.isValid());
}

void vfs_window::file_tree::dragMoveEvent(QDragMoveEvent* event) {

    event->setAccepted(destination_item(*event) != nullptr);
}

void vfs_window::file_tree::dropEvent(QDropEvent* event) {

    auto* target = destination_item(*event);
    if (!target) {
        event->ignore();
        return;
    }

    drop_destination = item_id(*target);
    event->acceptProposedAction();
}

QTreeWidgetItem* vfs_window::file_tree::destination_item(const QDropEvent& event) const {
    if (event.source() != this || !drag_source.isValid()) return nullptr;

    auto* target = itemAt(event.position().toPoint());
    if (!target || target == itemFromIndex(drag_source)->parent()) return nullptr;
    if (!(target->flags() & Qt::ItemIsDropEnabled)) return nullptr;

    return target;
}

vfs_window::vfs_window() {

    setWindowTitle(QStringLiteral("Виртуальная файловая система"));
    resize(QSize(1240, 800).boundedTo(screen()->availableSize() * 0.92));
    auto* splitter = new QSplitter(Qt::Vertical);
    splitter->setStyleSheet(QStringLiteral(R"(
        QLabel#current_path, QLabel#preview_title, QLabel#search_title {
            font-weight: bold;
        }
        QLineEdit, QComboBox, QPushButton {
            min-height: 28px;
        }
        QLineEdit {
            padding: 0 6px;
        }
        QPushButton {
            padding: 0 12px;
        }
        QPushButton#search_button {
            background: palette(highlight);
            color: palette(highlighted-text);
            border: 1px solid palette(highlight);
            border-radius: 4px;
            font-weight: bold;
        }
        QPushButton#search_button:hover, QPushButton#search_button:focus {
            border-color: palette(text);
        }
        QPushButton#search_button:pressed {
            background: palette(text);
            color: palette(base);
        }
        QTreeWidget::item, QListWidget::item {
            padding: 3px 5px;
        }
        QHeaderView::section {
            padding: 5px;
        }
    )"));

    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(16, 12, 16, 6);
    layout->setSpacing(10);
    auto* toolbar = new QHBoxLayout;
    current_path = new QLabel;
    current_path->setObjectName("current_path");
    current_path->setTextFormat(Qt::PlainText);
    current_path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    current_path->setWordWrap(true);
    current_path->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    mode_selector = new QComboBox;
    mode_selector->setObjectName("file_system");
    mode_selector->addItem(QStringLiteral("Ручная ВФС"));
    mode_selector->addItem(QStringLiteral("Демонстрационная ВФС"));
    auto* generate_button = new QPushButton(QStringLiteral("Создать демодерево…"));
    generate_button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
    toolbar->addWidget(current_path, 1);
    toolbar->addWidget(mode_selector);
    toolbar->addWidget(generate_button);
    layout->addLayout(toolbar);
    add_path_input(layout);

    tree = new file_tree(*this, content);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    tree->setItemDelegate(new file_row_delegate(tree));
    tree->setHeaderLabels({QStringLiteral("Виртуальное дерево"), QStringLiteral("Физический путь")});
    tree->setColumnWidth(0, width() * 3 / 10);
    tree->setUniformRowHeights(true);
    tree->setAlternatingRowColors(true);
    tree->setSortingEnabled(true);
    tree->sortItems(0, Qt::AscendingOrder);
    tree->installEventFilter(this);
    tree->viewport()->installEventFilter(this);

    auto* details = new QWidget;
    auto* detail_layout = new QVBoxLayout(details);
    detail_layout->setContentsMargins(6, 0, 0, 0);
    preview_title = new QLabel;
    preview_title->setObjectName("preview_title");
    detail_layout->addWidget(preview_title);
    preview = new QPlainTextEdit;
    preview->setReadOnly(true);
    preview->setLineWrapMode(QPlainTextEdit::NoWrap);
    preview->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    preview->document()->setDocumentMargin(10);
    preview->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    detail_layout->addWidget(preview);

    auto* browser = new QSplitter(Qt::Horizontal);
    browser->setChildrenCollapsible(false);
    browser->addWidget(tree);
    browser->addWidget(details);
    browser->setSizes({720, 480});
    layout->addWidget(browser, 1);

    auto* search_panel = new QWidget;
    auto* search_layout = new QVBoxLayout(search_panel);
    search_layout->setContentsMargins(16, 6, 16, 6);
    search_layout->setSpacing(8);
    add_search_widgets(search_layout);

    splitter->setChildrenCollapsible(false);
    splitter->addWidget(content);
    splitter->addWidget(search_panel);
    splitter->setSizes({520, 240});
    setCentralWidget(splitter);
    auto* hint = new QLabel(QStringLiteral(
        "Правый клик — меню записи    ·    Пробел — раскрыть каталог или перейти к результату"
    ));
    hint->setIndent(14);
    statusBar()->addWidget(hint);

    connect(mode_selector, &QComboBox::currentIndexChanged, this, &vfs_window::switch_file_system);
    connect(generate_button, &QPushButton::clicked, this, &vfs_window::generate_demo_tree);
    connect(tree, &QTreeWidget::currentItemChanged, this, &vfs_window::clear_preview);
    connect(tree, &QTreeWidget::customContextMenuRequested, this, &vfs_window::show_entry_menu);

    refresh_tree(current_directory);
}

bool vfs_window::eventFilter(QObject* watched, QEvent* event) {

    if (watched == tree->viewport() && event->type() == QEvent::MouseButtonDblClick) {
        auto* mouse_event = static_cast<QMouseEvent*>(event);
        auto* item = tree->itemAt(mouse_event->position().toPoint());
        if (mouse_event->button() == Qt::LeftButton && item &&
            std::holds_alternative<std::filesystem::path>(entry(item_id(*item)).contents)) {
            tree->setCurrentItem(item);
            show_preview();
            return true;
        }
    }

    if (event->type() != QEvent::KeyPress) {
        return QMainWindow::eventFilter(watched, event);
    }

    auto* key_event = static_cast<QKeyEvent*>(event);
    if (watched == results && key_event->key() == Qt::Key_Space) {
        auto* selected = results->currentItem();
        if (selected) open_entry(selected->data(Qt::UserRole).toULongLong());
        return true;
    }
    if (watched != tree) return QMainWindow::eventFilter(watched, event);
    if (key_event->modifiers() == Qt::ControlModifier) {
        switch (key_event->key()) {
        case Qt::Key_X:
            prepare_clipboard(clipboard_action::cut);
            return true;
        case Qt::Key_C:
            prepare_clipboard(clipboard_action::copy);
            return true;
        case Qt::Key_V:
            paste_entry();
            return true;
        }
    }

    switch (key_event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        show_preview();
        return true;
    case Qt::Key_S:
        if (key_event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) break;
        show_info();
        return true;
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
    }

    return QMainWindow::eventFilter(watched, event);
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
    clipboard.reset();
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

void vfs_window::show_entry_menu(const QPoint& position) {

    auto* selected = tree->itemAt(position);
    if (!selected) return;

    tree->setCurrentItem(selected);
    auto id = item_id(*selected);
    auto directory = std::holds_alternative<directory_entries>(entry(id).contents);
    QMenu menu(tree);

    if (directory) {
        menu.addAction(QStringLiteral("Создать каталог"), this, &vfs_window::create_directory);
        menu.addAction(QStringLiteral("Прикрепить файл"), this, &vfs_window::attach_file);
        menu.addAction(QStringLiteral("Вставить"), this, &vfs_window::paste_entry)
            ->setEnabled(clipboard.has_value());
    } else {
        menu.addAction(QStringLiteral("Перепривязать файл"), this, &vfs_window::rebind_file);
    }

    if (id != virtual_file_system::root_id) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Вырезать"), this, [this] {

            prepare_clipboard(clipboard_action::cut);
        });
        menu.addAction(QStringLiteral("Копировать"), this, [this] {

            prepare_clipboard(clipboard_action::copy);
        });
        menu.addAction(QStringLiteral("Перенести"), this, &vfs_window::move_entry);
        menu.addAction(QStringLiteral("Переименовать"), this, &vfs_window::rename_entry);
        menu.addAction(QStringLiteral("Удалить"), this, &vfs_window::remove_entry);
    }

    menu.exec(tree->viewport()->mapToGlobal(position));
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
    root->setFlags(root->flags() & ~Qt::ItemIsDragEnabled);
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
        if (clipboard && clipboard->action == clipboard_action::cut && clipboard->source == id) {
            (*item)->setForeground(0, Qt::gray);
            (*item)->setForeground(1, Qt::gray);
        }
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
            child->setFlags(child->flags() & ~Qt::ItemIsDropEnabled);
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

void vfs_window::clear_preview() {

    preview->clear();
    preview->setPlaceholderText(QStringLiteral("Enter — открыть файл\nS — сведения о записи"));
    preview_title->setText(QStringLiteral("Предпросмотр"));
}

void vfs_window::show_preview() {

    auto* selected = tree->currentItem();
    if (!selected) return;

    auto* path = std::get_if<std::filesystem::path>(&entry(item_id(*selected)).contents);
    if (!path) return;

    preview->setPlaceholderText(QStringLiteral("Файл пуст."));
    QFile file(*path);
    preview_title->setText(QStringLiteral("Предпросмотр"));
    auto error = open_linked_file(file);
    if (!error.isEmpty()) return preview->setPlainText(error);

    auto bytes = file.read(64 * 1024);
    if (file.error() != QFileDevice::NoError) {
        preview->setPlainText(QStringLiteral("Ошибка чтения. %1").arg(file.errorString()));
        return;
    }

    auto clipped = !file.atEnd();
    QStringDecoder decoder(QStringDecoder::Utf8, clipped ? QStringConverter::Flag::Default
                                                          : QStringConverter::Flag::Stateless);
    QString text = decoder(bytes);
    auto has_binary_control = std::ranges::any_of(bytes, [](unsigned char byte) {
        return byte < 32 && byte != '\t' && byte != '\r' && byte != '\n';
    });
    if (has_binary_control || decoder.hasError()) {
        preview->setPlainText(QStringLiteral("Двоичный файл или текст в кодировке, отличной от UTF-8."));
        return;
    }

    text.replace("\r\n", "\n");
    text.replace('\r', '\n');
    auto height = preview->viewport()->height() - 2 * preview->document()->documentMargin();
    auto line_limit = std::max(0, qFloor(height / preview->fontMetrics().height()));
    qsizetype end = 0;
    for (auto line = 0; line < line_limit && end < text.size(); ++line) {
        auto newline = text.indexOf('\n', end);
        end = newline == -1 ? text.size() : newline + 1;
    }

    clipped = clipped || end < text.size();
    preview_title->setText(clipped ? QStringLiteral("Показано только начало") : QStringLiteral("Предпросмотр"));
    text.truncate(end);
    if (text.endsWith('\n')) text.chop(1);
    preview->setPlainText(text);
}

void vfs_window::show_info() {

    auto* selected = tree->currentItem();
    if (!selected) return;

    auto id = item_id(*selected);
    auto path = QString::fromStdString(file_system->full_path(id).value());
    auto text = QStringLiteral("Виртуальный путь — %1").arg(path);
    preview_title->setText(QStringLiteral("Сведения"));
    const auto& contents = entry(id).contents;
    if (auto* children = std::get_if<directory_entries>(&contents)) {
        text += QStringLiteral("\nЧисло детей — %1").arg(children->size());
        preview->setPlainText(text);
        return;
    }

    const auto& physical_path = std::get<std::filesystem::path>(contents);

    text += QStringLiteral("\nФизический путь — %1\n").arg(display_path(physical_path));
    QFile file(physical_path);
    auto error = open_linked_file(file);
    text += error.isEmpty() ? QStringLiteral("Размер — %1 байт").arg(file.size()) : error;
    preview->setPlainText(text);
}

void vfs_window::prepare_clipboard(clipboard_action action) {

    auto* selected = tree->currentItem();
    if (!selected) return;

    auto id = item_id(*selected);
    if (id == virtual_file_system::root_id) return;

    if (clipboard && clipboard->action == clipboard_action::cut) {
        for (QTreeWidgetItemIterator item(tree); *item; ++item) {
            if (item_id(**item) != clipboard->source) continue;

            (*item)->setForeground(0, {});
            (*item)->setForeground(1, {});
            break;
        }
    }

    clipboard = clipboard_entry{id, action};
    if (action == clipboard_action::cut) {
        selected->setForeground(0, Qt::gray);
        selected->setForeground(1, Qt::gray);
    }
}

void vfs_window::paste_entry() {

    auto* selected = tree->currentItem();
    if (!selected || !clipboard) return;

    auto destination = item_id(*selected);
    if (!std::holds_alternative<directory_entries>(entry(destination).contents)) return;

    auto id = clipboard->source;
    if (clipboard->action == clipboard_action::cut) {
        move_to_directory(id, destination);
        return;
    }

    auto copy = file_system->copy(id, destination);
    if (!copy) return show_error(copy.error());

    clear_search_results();
    refresh_tree(*copy);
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

    clear_preview();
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

void vfs_window::move_to_directory(inode_id id, inode_id destination) {

    if (id != virtual_file_system::root_id && entry(id).parent == destination) {
        statusBar()->showMessage(QStringLiteral("Запись уже находится в этом каталоге."), 4000);
        return;
    }

    auto result = file_system->move(id, destination);
    if (!result) return show_error(result.error());

    clear_search_results();
    if (clipboard && clipboard->action == clipboard_action::cut && clipboard->source == id) {
        clipboard.reset();
    }
    refresh_tree(id);
    auto destination_path = QString::fromStdString(file_system->full_path(destination).value());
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
    if (clipboard && !file_system->at(clipboard->source)) clipboard.reset();

    clear_search_results();
    refresh_tree(parent);
}

void vfs_window::show_error(vfs_error error) {

    QMessageBox::warning(this, QStringLiteral("Ошибка ВФС"), error_message(error));
    tree->setFocus();
}
