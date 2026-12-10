#pragma once

#include "virtual_file_system.hpp"

#include <QMainWindow>

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class vfs_window : public QMainWindow {
    private:
        virtual_file_system file_system;
        inode_id current_directory = virtual_file_system::root_id;
        QLabel* current_path;
        QTreeWidget* tree;
        QPushButton* create_button;
        QPushButton* attach_button;
        QPushButton* rebind_button;
        QPushButton* rename_button;
        QPushButton* move_button;
        QPushButton* remove_button;

    public:
        vfs_window();

    private:
        bool eventFilter(QObject* watched, QEvent* event) override;
        void enter_selected_directory();
        void go_to_parent();
        void update_current_path();
        void update_actions();

        void refresh_tree(inode_id selection);
        void add_children(QTreeWidgetItem* parent);
        void select_item(QTreeWidgetItem* item);
        static inode_id item_id(const QTreeWidgetItem& item);
        const inode& entry(inode_id id) const;

        void create_directory();
        void attach_file();
        void rebind_file();
        void rename_entry();
        void move_entry();
        void remove_entry();
        void show_error(vfs_error error);
};
