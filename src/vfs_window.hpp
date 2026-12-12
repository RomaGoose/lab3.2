#pragma once

#include "virtual_file_system.hpp"

#include <QMainWindow>

#include <memory>
#include <optional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QVBoxLayout;
class QPlainTextEdit;
class QPoint;
class QTreeWidget;
class QTreeWidgetItem;

class vfs_window : public QMainWindow {
    private:
        class file_tree;

        enum class clipboard_action { cut, copy };

        struct clipboard_entry {
            inode_id source;
            clipboard_action action;
        };

        std::optional<clipboard_entry> clipboard;
        virtual_file_system manual_file_system;
        std::unique_ptr<virtual_file_system> demo_file_system;
        virtual_file_system* file_system = &manual_file_system;
        inode_id current_directory = virtual_file_system::root_id;
        QComboBox* mode_selector;
        QLabel* current_path;
        QTreeWidget* tree;
        QLineEdit* path_input;
        QMenu* completions;
        QLineEdit* search_query;
        QComboBox* index_selector;
        QComboBox* search_mode;
        QListWidget* results;
        QLabel* search_status;
        QPlainTextEdit* preview;
        QLabel* preview_title;

    public:
        vfs_window();

    private:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void switch_file_system(int index);
        void generate_demo_tree();
        void show_file_system(virtual_file_system& selected_file_system);
        void enter_selected_directory();
        void go_to_parent();
        void update_current_path();
        void show_entry_menu(const QPoint& position);

        void refresh_tree(inode_id selection);
        void add_children(QTreeWidgetItem* parent);
        void select_item(QTreeWidgetItem* item);
        static inode_id item_id(const QTreeWidgetItem& item);
        const inode& entry(inode_id id) const;

        void add_path_input(QVBoxLayout* layout);
        void complete_path();
        bool handle_path_key(QObject* watched, int key);

        void add_search_widgets(QVBoxLayout* layout);
        void run_search();
        void clear_search_results();
        void open_entry(inode_id id);

        void clear_preview();
        void show_preview();
        void show_info();

        void prepare_clipboard(clipboard_action action);
        void paste_entry();

        void create_directory();
        void attach_file();
        void rebind_file();
        void rename_entry();
        void move_entry();
        void move_to_directory(inode_id id, inode_id destination);
        void remove_entry();
        void show_error(vfs_error error);
};
