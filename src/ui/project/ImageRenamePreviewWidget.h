#pragma once

#include "services/project/PageManagementDraft.h"
#include "services/project/ProjectImageRenameService.h"

#include <QVector>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class ImageRenamePreviewWidget final : public QWidget {
    Q_OBJECT

public:
    ImageRenamePreviewWidget(const labelqt::services::PageManagementDraft& draft, QWidget* parent);
    ~ImageRenamePreviewWidget() override;

    void setTargetImageIndexes(QVector<int> imageIndexes);
    void updatePreview();

signals:
    void renameQueued(labelqt::services::ProjectImageRenamePlan plan);
    void previewChanged(labelqt::services::ProjectImageRenamePlan plan);

private:
    void buildUi();
    labelqt::services::ProjectImageRenameOptions options() const;

    const labelqt::services::PageManagementDraft& m_draft;
    QVector<int> m_targetImageIndexes;
    labelqt::services::ProjectImageRenamePlan m_incoming;
    QPlainTextEdit* m_patternEdit{nullptr};
    QSpinBox* m_startIndexSpinBox{nullptr};
    QLabel* m_statusLabel{nullptr};
    QPushButton* m_actionButton{nullptr};
};
