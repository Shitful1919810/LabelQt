#include "ui/automation/AutomationParameterDialog.h"
#include "ui/automation/AutomationScopeWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

namespace {
constexpr auto pathEditorObjectName = "automationParameterLineEdit";

void applyGroupStyles(QComboBox* comboBox, const QVector<labelqt::core::LabelGroupStyle>& groupStyles)
{
    for (int i = 0; i < comboBox->count() && i < groupStyles.size(); ++i) {
        const QColor color = groupStyles.at(i).groupColor;
        if (color.isValid()) {
            comboBox->setItemData(i, color, Qt::ForegroundRole);
        }
    }
}

bool defaultBoolValue(const QString& value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == QStringLiteral("true") || normalized == QStringLiteral("1") ||
           normalized == QStringLiteral("yes") || normalized == QStringLiteral("on");
}

QWidget* createPathEditor(QWidget* parent, const QString& defaultValue, const QString& parameterType)
{
    auto* container = new QWidget(parent);
    auto* pathLayout = new QHBoxLayout(container);
    pathLayout->setContentsMargins(0, 0, 0, 0);

    auto* lineEdit = new QLineEdit(defaultValue, container);
    lineEdit->setObjectName(QString::fromLatin1(pathEditorObjectName));
    auto* browseButton =
        new QPushButton(QCoreApplication::translate("AutomationParameterDialog", "Browse..."), container);
    pathLayout->addWidget(lineEdit);
    pathLayout->addWidget(browseButton);

    QObject::connect(browseButton, &QPushButton::clicked, container, [parent, lineEdit, parameterType]() {
        const QString currentPath = lineEdit->text();
        QString path;
        if (parameterType == QStringLiteral("directory")) {
            path = QFileDialog::getExistingDirectory(
                parent, QCoreApplication::translate("AutomationParameterDialog", "Choose Directory"), currentPath);
        }
        else {
            path = QFileDialog::getOpenFileName(
                parent, QCoreApplication::translate("AutomationParameterDialog", "Choose File"), currentPath);
        }
        if (!path.isEmpty()) {
            lineEdit->setText(path);
        }
    });

    return container;
}

QWidget* createEditor(QWidget* parent, const labelqt::services::AutomationParameter& parameter,
                      const QStringList& groups, const QVector<labelqt::core::LabelGroupStyle>& groupStyles)
{
    const QString parameterType = parameter.type.toLower();
    if (parameterType == "integer") {
        auto* editor = new QSpinBox(parent);
        editor->setRange(parameter.minimum, parameter.maximum);
        editor->setValue(parameter.defaultValue.toInt());
        return editor;
    }
    if (parameterType == QStringLiteral("group")) {
        auto* comboBox = new QComboBox(parent);
        comboBox->addItems(groups);
        if (!parameter.defaultValue.isEmpty()) {
            const int index = comboBox->findText(parameter.defaultValue);
            if (index >= 0) {
                comboBox->setCurrentIndex(index);
            }
        }
        applyGroupStyles(comboBox, groupStyles);
        return comboBox;
    }

    if (parameterType == QStringLiteral("choice") || parameterType == QStringLiteral("select") ||
        parameterType == QStringLiteral("enum")) {
        auto* comboBox = new QComboBox(parent);
        comboBox->addItems(parameter.options);
        if (!parameter.defaultValue.isEmpty()) {
            const int index = comboBox->findText(parameter.defaultValue);
            if (index >= 0) {
                comboBox->setCurrentIndex(index);
            }
        }
        return comboBox;
    }

    if (parameterType == QStringLiteral("bool") || parameterType == QStringLiteral("boolean")) {
        auto* checkBox = new QCheckBox(parent);
        checkBox->setChecked(defaultBoolValue(parameter.defaultValue));
        return checkBox;
    }

    if (parameterType == QStringLiteral("file") || parameterType == QStringLiteral("directory") ||
        parameterType == QStringLiteral("path")) {
        return createPathEditor(parent, parameter.defaultValue, parameterType);
    }

    if (parameterType == QStringLiteral("secret")) {
        auto* lineEdit = new QLineEdit(parent);
        lineEdit->setEchoMode(QLineEdit::Password);
        lineEdit->setPlaceholderText(
            QCoreApplication::translate("AutomationParameterDialog", "Leave empty to keep the stored secret"));
        return lineEdit;
    }

    if (parameterType == QStringLiteral("textarea") || parameterType == QStringLiteral("multiline")) {
        auto* plainTextEdit = new QPlainTextEdit(parent);
        plainTextEdit->setPlainText(parameter.defaultValue);
        plainTextEdit->setMinimumHeight(120);
        return plainTextEdit;
    }

    return new QLineEdit(parameter.defaultValue, parent);
}

AutomationParameterDialog::Values
collectValues(const QVector<QPair<labelqt::services::AutomationParameter, QWidget*>>& editors)
{
    AutomationParameterDialog::Values values;
    for (const auto& [parameter, editor] : editors) {
        const bool isSecret = parameter.type.compare(QStringLiteral("secret"), Qt::CaseInsensitive) == 0;
        if (auto* comboBox = qobject_cast<QComboBox*>(editor)) {
            values.parameters.insert(parameter.key, comboBox->currentText());
        }
        else if (auto* spin = qobject_cast<QSpinBox*>(editor))
            values.parameters.insert(parameter.key, spin->value());
        else if (auto* checkBox = qobject_cast<QCheckBox*>(editor)) {
            values.parameters.insert(parameter.key, checkBox->isChecked());
        }
        else if (auto* lineEdit = qobject_cast<QLineEdit*>(editor)) {
            if (isSecret) {
                const QString secretValue = lineEdit->text();
                if (!secretValue.isEmpty()) {
                    values.secrets.insert(parameter.secretKey, secretValue);
                }
            }
            else {
                values.parameters.insert(parameter.key, lineEdit->text());
            }
        }
        else if (auto* pathLineEdit = editor->findChild<QLineEdit*>(QString::fromLatin1(pathEditorObjectName))) {
            values.parameters.insert(parameter.key, pathLineEdit->text());
        }
        else if (auto* plainTextEdit = qobject_cast<QPlainTextEdit*>(editor)) {
            values.parameters.insert(parameter.key, plainTextEdit->toPlainText());
        }
    }
    return values;
}
} // namespace

std::optional<AutomationParameterDialog::Values>
AutomationParameterDialog::getValues(QWidget* parent, const labelqt::services::AutomationScript& script,
                                     const labelqt::core::Project& project, int current, QVector<int> selected,
                                     const QVector<labelqt::core::LabelGroupStyle>& groupStyles)
{
    if (!script.isCommand() && script.parameters.isEmpty())
        return Values{};

    QDialog dialog(parent);
    dialog.setWindowTitle(QCoreApplication::translate("AutomationParameterDialog", "Automation Parameters"));
    auto* layout = new QVBoxLayout(&dialog);
    AutomationScopeWidget* scope = nullptr;
    if (script.isCommand()) {
        dialog.setWindowTitle(script.name + " (" + script.version + ")");
        scope = new AutomationScopeWidget(script, project, current, std::move(selected), groupStyles, &dialog);
        layout->addWidget(scope);
        dialog.setMinimumWidth(390);
    }
    auto* form = new QWidget(&dialog);
    auto* formLayout = new QFormLayout(form);
    formLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    if (!script.parameters.isEmpty()) {
        auto* scroll = new QScrollArea(&dialog);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setWidget(form);
        layout->addWidget(scroll);
    }
    else
        form->hide();

    QVector<QPair<labelqt::services::AutomationParameter, QWidget*>> editors;
    editors.reserve(script.parameters.size());
    for (const labelqt::services::AutomationParameter& parameter : script.parameters) {
        QWidget* editor = createEditor(form, parameter, project.groups(), groupStyles);
        auto* label = new QLabel(parameter.label, form);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setBuddy(editor);
        formLayout->addRow(label, editor);
        editors.append({parameter, editor});
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    if (scope) {
        auto* run = buttons->button(QDialogButtonBox::Ok);
        run->setText(QCoreApplication::translate("AutomationParameterDialog", "Run"));
        run->setEnabled(scope->request().has_value());
        QObject::connect(scope, &AutomationScopeWidget::validChanged, run, &QPushButton::setEnabled);
    }
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    auto values = collectValues(editors);
    if (scope) {
        values.request = scope->request();
        if (!values.request)
            return std::nullopt;
        for (const auto& parameter : script.parameters)
            if (parameter.type == "group")
                values.parameters.insert(
                    parameter.key,
                    project.groupId(values.parameters.value(parameter.key).toString()).toString(QUuid::WithoutBraces));
    }
    return values;
}
