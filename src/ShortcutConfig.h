#ifndef SHORTCUT_CONFIG_H_
#define SHORTCUT_CONFIG_H_

#include <QKeySequence>
#include <QList>
#include <QMap>
#include <QString>
#include <QVector>
#include <QtGlobal>

class ShortcutConfig {
public:
	enum class Source {
		Configurable,
		Fixed,
		External
	};

	struct Definition {
		QString context;
		QString command;
		QString variant;
		QList<QKeySequence> defaults;
		quint64 scopes; // Bitmask of focus scopes in which the binding can be active.
		int maximumSequenceLength;
		Source source = Source::Configurable;
	};

	explicit ShortcutConfig(const QVector<Definition> &definitions);

	/**
	 * Load partial overrides. Failure leaves the previous bindings unchanged.
	 * A missing file restores the defaults.
	 */
	bool load(const QString &filename, QString *error);
	bool replaceExternal(const QVector<Definition> &definitions, QString *error);

	/** Return the effective bindings for a registered command variant. */
	QList<QKeySequence> bindings(const QString &context, const QString &command,
								 const QString &variant = QStringLiteral("normal")) const;

private:
	struct Entry {
		Definition definition;
		QList<QKeySequence> bindings;
	};

	static QString Key(const QString &context, const QString &command, const QString &variant);
	QString conflict(const QMap<QString, Entry> &entries, const QMap<QString, Entry> &baseline) const;

	QMap<QString, Entry> entries_;
};

#endif
