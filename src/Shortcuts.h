#ifndef SHORTCUTS_H_
#define SHORTCUTS_H_

#include "ShortcutConfig.h"

#include <vector>

class QAction;
class QKeyEvent;
class QWidget;
struct MenuData;

namespace Shortcuts {

QVector<ShortcutConfig::Definition> TextAreaDefinitions(quint64 scope);
void ApplyTextAreaBindings(const ShortcutConfig &config);

void Initialize(const QList<QAction *> &actions, QWidget *parent);
QString ActionId(const QAction *action);
QList<QKeySequence> Bindings(const QString &context, const QString &command,
							 const QString &variant = QStringLiteral("normal"));
bool Matches(const QString &context, const QString &command, const QKeyEvent *event);
bool IsActionShortcut(const QKeySequence &sequence);
bool UpdateUserMenus(const std::vector<MenuData> &shell, const std::vector<MenuData> &macro,
					 const std::vector<MenuData> &background, QString *error);

}

#endif
