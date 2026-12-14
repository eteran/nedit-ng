#include "ShortcutConfig.h"
#include "Yaml.h"

#include <QFile>
#include <QFileInfo>
#include <QSet>

namespace {

bool SequencesOverlap(const QKeySequence &first, const QKeySequence &second) {
	return first.matches(second) != QKeySequence::NoMatch ||
		   second.matches(first) != QKeySequence::NoMatch;
}

bool IsValidSequence(const QString &text, const QKeySequence &sequence, int maximumLength) {
	if (sequence.isEmpty() || sequence.count() > maximumLength ||
		sequence.toString(QKeySequence::PortableText).isEmpty()) {
		return false;
	}

	int parts = 1;
	QString part;
	for (const QChar character : text) {
		const QString trimmedPart = part.trimmed();
		const bool expectingKey = trimmedPart.isEmpty() ||
			(trimmedPart.endsWith(QLatin1Char('+')) &&
			 trimmedPart != QStringLiteral("+") && !trimmedPart.endsWith(QStringLiteral("++")));
		if (character == QLatin1Char(',') && !expectingKey) {
			++parts;
			part.clear();
		} else {
			part.append(character);
		}
	}
	if (part.trimmed().isEmpty() || parts != sequence.count()) {
		return false;
	}

	for (int i = 0; i < sequence.count(); ++i) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const int key = static_cast<int>(sequence[i].key());
#else
		const int key = sequence[i] & ~static_cast<int>(Qt::KeyboardModifierMask);
#endif
		if (key == 0 || key == Qt::Key_unknown) {
			return false;
		}
	}
	return true;
}

}

ShortcutConfig::ShortcutConfig(const QVector<Definition> &definitions) {
	for (const Definition &definition : definitions) {
		const QString key = Key(definition.context, definition.command, definition.variant);
		Q_ASSERT(!entries_.contains(key));
		Q_ASSERT(!definition.context.isEmpty() && !definition.context.contains(QLatin1Char('.')));
		Q_ASSERT(!definition.command.isEmpty() && !definition.command.contains(QLatin1Char('.')));
		Q_ASSERT(!definition.variant.isEmpty() && !definition.variant.contains(QLatin1Char('.')));
		Q_ASSERT(definition.scopes != 0);
		Q_ASSERT(definition.maximumSequenceLength > 0 && definition.maximumSequenceLength <= 4);
		entries_.insert(key, {definition, definition.defaults});
	}
}

QString ShortcutConfig::Key(const QString &context, const QString &command, const QString &variant) {
	return context + QLatin1Char('.') + command + QLatin1Char('.') + variant;
}

QList<QKeySequence> ShortcutConfig::bindings(const QString &context, const QString &command, const QString &variant) const {
	const auto it = entries_.constFind(Key(context, command, variant));
	Q_ASSERT(it != entries_.cend());
	return it.value().bindings;
}

QString ShortcutConfig::conflict(const QMap<QString, Entry> &entries, const QMap<QString, Entry> &baseline) const {
	for (auto first = entries.cbegin(); first != entries.cend(); ++first) {
		auto second = first;
		for (++second; second != entries.cend(); ++second) {
			if ((first->definition.scopes & second->definition.scopes) == 0) {
				continue;
			}
			for (const QKeySequence &a : first->bindings) {
				for (const QKeySequence &b : second->bindings) {
					if (!SequencesOverlap(a, b)) {
						continue;
					}

					const auto oldFirst = baseline.constFind(first.key());
					const auto oldSecond = baseline.constFind(second.key());
					if (oldFirst != baseline.cend() && oldSecond != baseline.cend() &&
						oldFirst->bindings.contains(a) && oldSecond->bindings.contains(b)) {
						continue;
					}
					return QStringLiteral("%1 (%2) conflicts with %3 (%4)")
						.arg(first.key(), a.toString(QKeySequence::PortableText),
							 second.key(), b.toString(QKeySequence::PortableText));
				}
			}
		}
	}
	return QString();
}

bool ShortcutConfig::load(const QString &filename, QString *error) {
	Q_ASSERT(error);
	error->clear();

	QMap<QString, Entry> candidate = entries_;
	for (auto it = candidate.begin(); it != candidate.end(); ++it) {
		it->bindings = it->definition.defaults;
	}
	const QMap<QString, Entry> baseline = candidate;

	const QFileInfo info(filename);
	if (!info.exists() && !info.isSymLink()) {
		entries_ = candidate;
		return true;
	}

	QFile file(filename);
	if (!file.open(QIODevice::ReadOnly)) {
		*error = QStringLiteral("%1: %2").arg(filename, file.errorString());
		return false;
	}
	const QByteArray content = file.readAll();
	if (file.error() != QFileDevice::NoError) {
		*error = QStringLiteral("%1: %2").arg(filename, file.errorString());
		return false;
	}

	try {
		const std::vector<YAML::Node> documents = YAML::LoadAll(std::string(content.constData(), static_cast<size_t>(content.size())));
		if (documents.size() > 1) {
			*error = QStringLiteral("Expected a single YAML document");
			return false;
		}
		const YAML::Node root = documents.empty() ? YAML::Node() : documents.front();
		if (!root.IsMap() && !root.IsNull()) {
			*error = QStringLiteral("Expected a mapping of shortcut contexts");
			return false;
		}

		QSet<QString> contexts;
		QSet<QString> commands;
		QSet<QString> variants;
		for (const auto &context : root) {
			const QString contextName = context.first.as<QString>();
			if (contexts.contains(contextName)) {
				*error = QStringLiteral("Duplicate context: %1").arg(contextName);
				return false;
			}
			contexts.insert(contextName);
			bool knownContext = false;
			for (auto it = candidate.cbegin(); it != candidate.cend(); ++it) {
				if (it->definition.context == contextName) {
					knownContext = true;
					break;
				}
			}
			if (!knownContext) {
				*error = QStringLiteral("Unknown context: %1").arg(contextName);
				return false;
			}
			if (!context.second.IsMap()) {
				*error = QStringLiteral("%1: expected a command mapping").arg(contextName);
				return false;
			}

			for (const auto &command : context.second) {
				const QString commandName = command.first.as<QString>();
				const QString commandKey = contextName + QLatin1Char('.') + commandName;
				if (commands.contains(commandKey)) {
					*error = QStringLiteral("Duplicate command: %1").arg(commandKey);
					return false;
				}
				commands.insert(commandKey);

				auto applyVariant = [&](const QString &variant, const YAML::Node &value) {
					const QString key = Key(contextName, commandName, variant);
					auto it = candidate.find(key);
					if (it == candidate.end()) {
						*error = QStringLiteral("Unknown shortcut: %1").arg(key);
						return false;
					}
					if (it->definition.source == Source::Fixed) {
						*error = QStringLiteral("%1: this shortcut is fixed and cannot be configured").arg(key);
						return false;
					}
					if (it->definition.source == Source::External) {
						*error = QStringLiteral("%1: this shortcut is configured elsewhere").arg(key);
						return false;
					}
					if (variants.contains(key)) {
						*error = QStringLiteral("Duplicate shortcut: %1").arg(key);
						return false;
					}
					variants.insert(key);
					if (!value.IsSequence()) {
						*error = QStringLiteral("%1: expected a list of key sequences").arg(key);
						return false;
					}

					QList<QKeySequence> sequences;
					for (const YAML::Node &item : value) {
						const QString text = item.as<QString>();
						const QKeySequence sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
						if (!IsValidSequence(text, sequence, it->definition.maximumSequenceLength)) {
							*error = QStringLiteral("%1: invalid or unsupported key sequence: %2").arg(key, text);
							return false;
						}
						for (const QKeySequence &existing : sequences) {
							if (SequencesOverlap(existing, sequence)) {
								*error = QStringLiteral("%1: duplicate or overlapping key sequences: %2 and %3")
											 .arg(key, existing.toString(QKeySequence::PortableText), text);
								return false;
							}
						}
						sequences.append(sequence);
					}
					it->bindings = sequences;
					return true;
				};

				if (command.second.IsSequence()) {
					if (!applyVariant(QStringLiteral("normal"), command.second)) {
						return false;
					}
				} else if (command.second.IsMap()) {
					if (command.second.size() == 0) {
						*error = QStringLiteral("%1: expected at least one variant").arg(commandKey);
						return false;
					}
					for (const auto &variant : command.second) {
						if (!applyVariant(variant.first.as<QString>(), variant.second)) {
							return false;
						}
					}
				} else {
					*error = QStringLiteral("%1: expected a key sequence list or variant mapping").arg(commandKey);
					return false;
				}
			}
		}
	} catch (const YAML::Exception &exception) {
		*error = QStringLiteral("%1: %2").arg(filename, QString::fromUtf8(exception.what()));
		return false;
	}

	*error = conflict(candidate, baseline);
	if (!error->isEmpty()) {
		return false;
	}
	entries_ = candidate;
	return true;
}

bool ShortcutConfig::replaceExternal(const QVector<Definition> &definitions, QString *error) {
	Q_ASSERT(error);
	QMap<QString, Entry> candidate = entries_;
	for (auto it = candidate.begin(); it != candidate.end();) {
		if (it->definition.source == Source::External) {
			it = candidate.erase(it);
		} else {
			++it;
		}
	}
	for (const Definition &definition : definitions) {
		Q_ASSERT(definition.source == Source::External);
		const QString key = Key(definition.context, definition.command, definition.variant);
		Q_ASSERT(!candidate.contains(key));
		candidate.insert(key, {definition, definition.defaults});
	}
	*error = conflict(candidate, entries_);
	if (!error->isEmpty()) {
		return false;
	}
	entries_ = candidate;
	return true;
}
