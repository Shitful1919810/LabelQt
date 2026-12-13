#pragma once

#include "core/Label.h"
#include "core/Project.h"
#include "core/UndoStack.h"
#include "services/label/LabelChange.h"
#include "services/label/ProjectTextSearchService.h"
#include <QThread>
#include <expected>

#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <functional>

namespace labelqt::services {
class ProjectController;

struct LabelEditResult {
    bool changed{false};
    int selectedLabelIndex{-1};
    QVector<int> selectedLabelIndexes;
    QVector<int> changedLabelIndexes;
};

struct LabelEditCommandTexts {
    QString addLabel;
    QString editLabelText;
    QString changeLabelGroup;
    QString moveLabel;
    QString deleteLabels;
    QString reorderLabels;
    QString pasteLabels;
    QString addGroup;
    QString removeGroup;
    QString addLabelMessage;
    QString deleteLabelMessage;
    QString editLabelTextMessage;
    QString changeLabelGroupMessage;
    QString moveLabelMessage;
    QString reorderLabelsMessage;
    QString pasteLabelsMessage;
    QString addGroupMessage;
    QString removeGroupMessage;
};

class LabelEditController : public QObject {
public:
    using LabelSelectedCallback = std::function<void(int imageIndex, int labelIndex)>;
    using LabelsSelectedCallback = std::function<void(int imageIndex, QVector<int> labelIndexes)>;
    using ImageSelectionClearedCallback = std::function<void(int imageIndex)>;
    using ProjectChangedCallback = std::function<void()>;
    using DirtyCallback = std::function<void()>;

    LabelEditController(labelqt::core::Project& project, labelqt::core::UndoStack& undoStack,
                        LabelEditCommandTexts commandTexts);
    LabelEditController(ProjectController& controller, labelqt::core::UndoStack& undoStack,
                        LabelEditCommandTexts commandTexts);
    bool belongsTo(const ProjectController& controller) const noexcept
    {
        return m_controller == &controller;
    }

    void setCallbacks(LabelSelectedCallback labelSelected, LabelsSelectedCallback labelsSelected,
                      ImageSelectionClearedCallback imageSelectionCleared, ProjectChangedCallback projectChanged,
                      DirtyCallback dirty);

    LabelEditResult addGroup(const QString& group);
    LabelEditResult removeGroup(const QString& group, const QString& fallbackGroup);
    LabelEditResult addLabel(int imageIndex, const labelqt::core::Label& label);
    LabelEditResult pasteLabels(int imageIndex, QVector<labelqt::core::Label> labels, int insertAfterLabelIndex);
    LabelEditResult deleteLabels(int imageIndex, const QVector<int>& labelIndexes);
    LabelEditResult changeLabelsGroup(int imageIndex, const QVector<int>& labelIndexes, const QString& group);
    LabelEditResult reorderLabels(int imageIndex, QVector<int> sourceIndexes, int insertBeforeSourceIndex);
    LabelEditResult setLabelText(int imageIndex, int labelIndex, const QString& text, bool registerUndo = true);
    LabelEditResult setLabelGroup(int imageIndex, int labelIndex, const QString& group, bool registerUndo = true);
    LabelEditResult setLabelPosition(int imageIndex, int labelIndex, QPointF normalizedPosition,
                                     bool registerUndo = true);
    LabelEditResult setLabelPositions(int imageIndex, QVector<int> labelIndexes, QVector<QPointF> normalizedPositions,
                                      bool registerUndo = true);
    void registerLabelTextUndo(int imageIndex, int labelIndex, const QString& oldText, const QString& newText);
    void registerLabelGroupUndo(int imageIndex, int labelIndex, const QString& oldGroup, const QString& newGroup);
    std::expected<bool, QString> replaceTexts(const QByteArray& revision, QVector<LabelTextReplacement> edits,
                                              const QString& commandText);
    bool validateChanges(const QVector<LabelChange>& changes) const;
    std::expected<LabelCommitReceipt, LabelCommitError> commitChanges(QVector<LabelChange> changes,
                                                                      const QString& commandText);

private:
    void pushUndo(const QString& text, const QString& message, std::function<void()> undo, std::function<void()> redo);
    void applyLabelText(int imageIndex, int labelIndex, const QString& text);
    bool writeLabelText(int imageIndex, int labelIndex, const QString& text);
    struct CommittedLabelChange {
        LabelChange forward;
        LabelChange reverse;
        std::optional<labelqt::core::Label> addition;
    };
    std::expected<QVector<CommittedLabelChange>, LabelCommitError> prepareChanges(const QVector<LabelChange>& changes) const;
    bool applyCommittedChanges(const QVector<CommittedLabelChange>& changes, bool forward);
    void applyLabelGroup(int imageIndex, int labelIndex, const QString& group);
    void applyLabelPosition(int imageIndex, int labelIndex, QPointF normalizedPosition);
    void applyBatchLabelPositions(int imageIndex, QVector<int> labelIndexes, QVector<QPointF> normalizedPositions);
    void applyLabelOrder(int imageIndex, QVector<labelqt::core::Label> labels, QVector<int> selectedIndexes);
    void applyBatchLabelGroups(int imageIndex, QVector<int> labelIndexes, QVector<QString> groups);
    void applyBatchLabelDeleted(int imageIndex, QVector<int> labelIndexes, QVector<bool> deleted);
    void applyGroupsAndLabelGroups(QStringList groups, QHash<QString, QUuid> ids,
                                   QVector<QVector<QString>> labelGroups);
    QVector<QVector<QString>> currentLabelGroups() const;
    labelqt::core::ImageEntry* imageAt(int imageIndex);
    const labelqt::core::ImageEntry* imageAt(int imageIndex) const;
    bool hasGroup(const QString& group) const;
    void markDirty();

    labelqt::core::Project& m_project;
    ProjectController* m_controller{nullptr};
    QThread* const m_ownerThread{QThread::currentThread()};
    labelqt::core::UndoStack& m_undoStack;
    LabelEditCommandTexts m_commandTexts;
    LabelSelectedCallback m_labelSelected;
    LabelsSelectedCallback m_labelsSelected;
    ImageSelectionClearedCallback m_imageSelectionCleared;
    ProjectChangedCallback m_projectChanged;
    DirtyCallback m_dirty;
};

} // namespace labelqt::services
