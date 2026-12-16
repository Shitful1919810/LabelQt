#pragma once

#include "core/AppPreferences.h"

#include <QColor>
#include <QKeySequence>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QVector>

class QPlainTextEdit;

class LabelNumberDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

class LabelTextDelegate final : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit LabelTextDelegate(QObject* parent = nullptr);

    void setCommitShortcut(QKeySequence shortcut);
    void setMaximumTextRows(int rows);
    int maximumTextHeight(const QFontMetrics& metrics) const;
    void destroyEditor(QWidget* editor, const QModelIndex& index) const override;
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const override;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

signals:
    void editorCreated(QPlainTextEdit* editor) const;
    void editorHeightHintChanged(QPersistentModelIndex index, int height) const;
    void editorTextChanged(QPersistentModelIndex index, QString text) const;
    void editorTextPreviewFinished(QPersistentModelIndex index) const;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    mutable QPersistentModelIndex m_editingIndex;
    mutable QPointer<QWidget> m_editor;

    QKeySequence m_commitShortcut{QStringLiteral("Ctrl+Return")};
    int m_maximumTextRows{4};
};

class LabelGroupDelegate final : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit LabelGroupDelegate(QObject* parent = nullptr);

    void setGroups(QStringList groups, QVector<labelqt::core::LabelGroupStyle> groupStyles);
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    QColor colorForGroup(const QString& group) const;

    QStringList m_groups;
    QVector<labelqt::core::LabelGroupStyle> m_groupStyles;
};
