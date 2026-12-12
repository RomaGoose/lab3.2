#include "vfs_window.hpp"

#include <gtest/gtest.h>
#include <QApplication>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

namespace {

class clipboard_test : public testing::Test {
    protected:
        vfs_window window;
        QTreeWidget* tree = window.findChild<QTreeWidget*>();
        QString file_name;
        qulonglong source_id;
        qulonglong parent_id;
        qulonglong destination_id;

        void SetUp() override {

            auto* mode = window.findChild<QComboBox*>(QStringLiteral("file_system"));
            ASSERT_NE(mode, nullptr);
            QTimer::singleShot(0, &window, [] {

                auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                ASSERT_NE(dialog, nullptr);
                dialog->accept();
            });
            mode->setCurrentIndex(1);
            auto* root = tree->topLevelItem(0);
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->text(1).isEmpty()) continue;
                auto* parent = (*it)->parent();
                if (parent == root) continue;
                auto name = (*it)->text(0);
                for (int i = 0; i < root->childCount(); ++i) {
                    auto* destination = root->child(i);
                    if (destination == parent || !destination->text(1).isEmpty()) continue;
                    if (child_named(destination, name)) continue;
                    if (child_named(destination, parent->text(0))) continue;
                    auto* ancestor = parent->parent();
                    while (ancestor && ancestor != destination) {
                        ancestor = ancestor->parent();
                    }
                    if (ancestor) continue;

                    file_name = name;
                    source_id = id(*it);
                    parent_id = id(parent);
                    destination_id = id(destination);
                    tree->setCurrentItem(*it);
                    return;
                }
            }
            FAIL() << "Demo needs a nested file and a different destination directory";
        }

        static qulonglong id(QTreeWidgetItem* item) {

            return item->data(0, Qt::UserRole).toULongLong();
        }

        static QTreeWidgetItem* child_named(QTreeWidgetItem* parent, const QString& name) {

            for (int i = 0; i < parent->childCount(); ++i) {
                if (parent->child(i)->text(0) == name) return parent->child(i);
            }

            return nullptr;
        }

        QTreeWidgetItem* item(qulonglong wanted) {

            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if (id(*it) == wanted) return *it;
            }

            return nullptr;
        }

        void open_menu(QTreeWidgetItem* row) {

            window.show();
            for (auto* parent = row->parent(); parent; parent = parent->parent()) {
                parent->setExpanded(true);
            }
            tree->scrollToItem(row);
            auto* viewport = tree->viewport();
            auto position = tree->visualItemRect(row).center();
            QContextMenuEvent event(QContextMenuEvent::Mouse, position, viewport->mapToGlobal(position));
            QApplication::sendEvent(viewport, &event);
        }

        static void activate_menu_action(const QString& text) {

            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_NE(menu, nullptr);
            for (auto* action : menu->actions()) {
                if (action->text() != text || !action->isEnabled()) continue;

                menu->setActiveAction(action);
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QApplication::sendEvent(menu, &enter);
                return;
            }

            menu->close();
            FAIL() << text.toStdString();
        }

        void press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::ControlModifier) {

            QKeyEvent event(QEvent::KeyPress, key, modifiers);
            QApplication::sendEvent(tree, &event);
        }
};

TEST_F(clipboard_test, cut_mark_survives_entering_source_directory) {

    press(Qt::Key_X);
    tree->setCurrentItem(item(parent_id));
    press(Qt::Key_Right, Qt::NoModifier);

    auto* source = item(source_id);
    ASSERT_NE(source, nullptr);
    EXPECT_EQ(source->foreground(0).color(), QColor(Qt::gray));
    EXPECT_EQ(source->foreground(1).color(), QColor(Qt::gray));
}

TEST_F(clipboard_test, cut_pastes_same_inode_into_selected_directory) {

    press(Qt::Key_X);
    tree->setCurrentItem(item(destination_id));
    press(Qt::Key_V);

    auto* moved = child_named(item(destination_id), file_name);
    ASSERT_NE(moved, nullptr);
    EXPECT_EQ(id(moved), source_id);
    EXPECT_EQ(moved->foreground(0).style(), Qt::NoBrush);
    EXPECT_EQ(child_named(item(parent_id), file_name), nullptr);
}

TEST_F(clipboard_test, copy_attaches_an_independent_inode_to_same_physical_file) {

    press(Qt::Key_C);
    tree->setCurrentItem(item(destination_id));
    press(Qt::Key_V);

    auto* copy = child_named(item(destination_id), file_name);
    auto* original = child_named(item(parent_id), file_name);
    ASSERT_NE(copy, nullptr);
    ASSERT_NE(original, nullptr);
    EXPECT_NE(id(copy), source_id);
    EXPECT_EQ(copy->text(1), original->text(1));
}

TEST_F(clipboard_test, cut_can_be_retried_after_name_conflict) {

    press(Qt::Key_C);
    tree->setCurrentItem(item(destination_id));
    press(Qt::Key_V);
    auto* occupied = child_named(item(destination_id), file_name);
    ASSERT_NE(occupied, nullptr);
    auto occupied_id = id(occupied);

    tree->setCurrentItem(item(source_id));
    press(Qt::Key_X);
    tree->setCurrentItem(item(destination_id));
    QString warning;
    QTimer::singleShot(0, &window, [&] {

        auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!dialog) return;

        warning = dialog->text();
        dialog->accept();
    });
    press(Qt::Key_V);
    ASSERT_TRUE(warning.contains(QStringLiteral("с таким именем")));
    auto* original = child_named(item(parent_id), file_name);
    auto* existing = child_named(item(destination_id), file_name);
    ASSERT_NE(original, nullptr);
    ASSERT_NE(existing, nullptr);
    EXPECT_EQ(id(original), source_id);
    EXPECT_EQ(id(existing), occupied_id);
    EXPECT_EQ(original->foreground(0).color(), QColor(Qt::gray));

    for (QTreeWidgetItemIterator it(tree); *it; ++it) {
        if (!(*it)->text(1).isEmpty() || child_named(*it, file_name)) continue;
        auto retry_id = id(*it);
        tree->setCurrentItem(*it);
        press(Qt::Key_V);
        auto* moved = child_named(item(retry_id), file_name);
        ASSERT_NE(moved, nullptr);
        EXPECT_EQ(id(moved), source_id);
        return;
    }
    FAIL() << "Demo needs another destination for retry";
}

TEST_F(clipboard_test, context_menu_copies_the_clicked_file) {

    tree->setCurrentItem(item(destination_id));
    QTimer::singleShot(0, &window, [] {

        activate_menu_action(QStringLiteral("Копировать"));
    });
    open_menu(item(source_id));

    QTimer::singleShot(0, &window, [] {

        activate_menu_action(QStringLiteral("Вставить"));
    });
    open_menu(item(destination_id));

    auto* copy = child_named(item(destination_id), file_name);
    ASSERT_NE(copy, nullptr);
    EXPECT_NE(id(copy), source_id);
}

TEST_F(clipboard_test, cuts_directory_with_keyboard_and_pastes_it_from_menu) {

    auto* folder = item(parent_id);
    auto folder_name = folder->text(0);
    tree->setCurrentItem(folder);
    press(Qt::Key_X);
    EXPECT_EQ(item(parent_id)->foreground(0).color(), QColor(Qt::gray));

    QTimer::singleShot(0, &window, [] {

        activate_menu_action(QStringLiteral("Вставить"));
    });
    open_menu(item(destination_id));

    auto* moved = child_named(item(destination_id), folder_name);
    ASSERT_NE(moved, nullptr);
    EXPECT_EQ(id(moved), parent_id);
    EXPECT_EQ(item(source_id)->parent(), moved);
    EXPECT_EQ(moved->foreground(0).style(), Qt::NoBrush);
}

TEST_F(clipboard_test, copies_directory_from_menu_and_pastes_it_with_keyboard) {

    auto* folder = item(parent_id);
    auto folder_name = folder->text(0);
    QTimer::singleShot(0, &window, [] {

        activate_menu_action(QStringLiteral("Копировать"));
    });
    open_menu(folder);

    tree->setCurrentItem(item(destination_id));
    press(Qt::Key_V);

    auto* copied = child_named(item(destination_id), folder_name);
    ASSERT_NE(copied, nullptr);
    EXPECT_NE(id(copied), parent_id);
    auto* copied_file = child_named(copied, file_name);
    ASSERT_NE(copied_file, nullptr);
    EXPECT_EQ(copied_file->text(1), item(source_id)->text(1));
}

TEST_F(clipboard_test, input_dialog_uses_text_clipboard_shortcuts) {

    auto edit_text = [] {

        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        auto* field = dialog->findChild<QLineEdit*>();
        ASSERT_NE(field, nullptr);
        field->setText(QStringLiteral("alpha beta"));
        field->setSelection(0, 5);
        auto key = [&](Qt::Key value) {

            QKeyEvent event(QEvent::KeyPress, value, Qt::ControlModifier);
            QApplication::sendEvent(field, &event);
        };
        key(Qt::Key_C);
        field->setCursorPosition(10);
        key(Qt::Key_V);
        EXPECT_EQ(field->text(), QStringLiteral("alpha betaalpha"));
        field->selectAll();
        key(Qt::Key_X);
        EXPECT_TRUE(field->text().isEmpty());
        key(Qt::Key_V);
        EXPECT_EQ(field->text(), QStringLiteral("alpha betaalpha"));
        dialog->reject();
    };
    QTimer::singleShot(0, &window, [&] {

        QTimer::singleShot(0, &window, edit_text);
        activate_menu_action(QStringLiteral("Переименовать"));
    });
    open_menu(item(source_id));
}

}

int main(int argc, char** argv) {

    QApplication application(argc, argv);
    testing::InitGoogleTest(&argc, argv);

    return RUN_ALL_TESTS();
}
