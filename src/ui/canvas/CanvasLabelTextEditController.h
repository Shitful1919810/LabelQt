#pragma once
#include "core/AppPreferences.h"

#include <QKeySequence>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>

class CanvasLabelTextEditor;
class ImageCanvas;
class QEvent;
class QFont;

class CanvasLabelTextEditController final : public QObject {
    Q_OBJECT

public:
    explicit CanvasLabelTextEditController(QObject* parent = nullptr);
    ~CanvasLabelTextEditController() override;

    void setPreferences(const labelqt::core::AppPreferences& preferences);
    bool isEditing() const noexcept;
    bool isEditorObject(QObject* object) const noexcept;
    bool hasEditorFocus() const noexcept;
    int imageIndex() const noexcept;
    int labelIndex() const noexcept;

    void open(ImageCanvas* canvas, int imageIndex, int labelIndex, const QString& text, const QFont& font);
    void commit();
    void cancel();
    void close();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void previewTextChanged(int labelIndex, QString text);
    void textCommitted(int imageIndex, int labelIndex, QString text);
    void closed(int labelIndex);

private:
    void tearDownEditor(bool notifyClosed);
    void repositionEditor();
    void scheduleEditorReposition();

    QPointer<ImageCanvas> m_canvas;
    labelqt::core::AppPreferences m_preferences;
    QPointer<CanvasLabelTextEditor> m_editor;
    QMetaObject::Connection m_viewportStateConnection;
    int m_imageIndex{-1};
    int m_labelIndex{-1};
    bool m_editorRepositionScheduled{false};
};
