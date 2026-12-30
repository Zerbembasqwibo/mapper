/*
 *    Copyright 2026 Zerbembasqwibo
 *
 *    This file is part of OpenOrienteering.
 *
 *    OpenOrienteering is free software: you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation, either version 3 of the License, or
 *    (at your option) any later version.
 *
 *    OpenOrienteering is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with OpenOrienteering.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "distance_check.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QtGlobal>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QBitmap>
#include <QPainter>
#include <QPainterPathStroker>
#include <QRectF>
#include <QRegion>
#include <QTransform>
#include <QStringList>
#include <QVariant>

#include "settings.h"
#include "core/map.h"
#include "core/map_part.h"
#include "core/path_coord.h"
#include "core/renderables/renderable.h"
#include "core/objects/object.h"
#include "core/symbols/combined_symbol.h"
#include "core/symbols/line_symbol.h"
#include "core/symbols/symbol.h"


namespace OpenOrienteering {

namespace {

/// The rules table, as exported from the spreadsheet "Avståndsregler ISOM 2017-2".
const char* const builtin_rules_csv = R"CSV(Nr;Mått mm (1:15 000);Nivå;Appens åtgärd;Kontrolleras;A-kod;B-kod;Regel-kod
1;0,15;Krav;Flytta;Vid placering;punkt;punkt+samma-färg;gap
2;0,15;Rekommendation;Flytta;Vid placering;"204;205";"linje+samma-färg;yta+206+samma-färg;yta+301+samma-färg;yta+302+samma-färg;yta+307+samma-färg;yta+501+samma-färg;yta+520+samma-färg;yta+521+samma-färg;yta+522+samma-färg;yta+523+samma-färg";gap
3;0,15;Rekommendation;Flytta;Vid placering;punkt;"linje+samma-färg;yta+206+samma-färg;yta+301+samma-färg;yta+302+samma-färg;yta+307+samma-färg;yta+501+samma-färg;yta+520+samma-färg;yta+521+samma-färg;yta+522+samma-färg;yta+523+samma-färg";gap
4;;Tillåtet;Ingen;Vid placering;punkt+!brun;"101;102;103";allowed
5;0,15;Rekommendation;Flytta;Vid placering;linje;linje+samma-färg;gap
6;;Tillåtet;Ingen;Vid placering;"105;106;304;305;306;502;503;504;505;506;507;508;510;511;513;514;515;516;517;518";"105;106;304;305;306;502;503;504;505;506;507;508;510;511;513;514;515;516;517;518";allowed
7;;Tillåtet;Ingen;Vid placering;"101;102;103";"105;106;107";allowed
8;;Tillåtet;Ingen;Vid placering;"101;102;103";104;allowed
9;;Tillåtet;Ingen;Vid placering;"511;513";"505;516";allowed
10;0,15;Rekommendation;Flytta;Vid placering;linje;linje+annan-färg;gap
11;;Rekommendation;Varna;Vid placering;"101;102;103";"201;202";overlap
12;;Tillåtet;Ingen;Vid placering;"304;305;306;516";"101;102;103;304;305;306";allowed
13;;Tillåtet;Ingen;Vid placering;"201;202";"109;110";allowed
14;0,15;Rekommendation;Flytta;Vid placering;"yta+206;yta+301;yta+302;yta+307;yta+501;yta+520;yta+521;yta+522;yta+523";alla+samma-färg+!113+!114+!208-212;gap
15;;Rekommendation;Varna;Vid placering;"113;114;208-212;308";"punkt;linje";interfere
16;0,4;Rekommendation;Flytta;Vid placering;oframkomlig+!201+!206;oframkomlig+!201+!206;gap
17;0,4;Krav;Varna;Vid placering;"515;518";-;opening
18;0,25;Krav;Varna;Vid placering;linje;-;opening
19;0;Krav;Flytta;Vid placering;"109;110";"101;102;103";notouch
20;0;Krav;Flytta;Vid placering;111;brun+!113+!114;notouch
21;0;Krav;Flytta;Vid placering;112;brun+!113+!114;notouch
22;0;Krav;Flytta;Vid placering;115;brun+!113+!114;notouch
23;;Krav;Bryt linje;Vid placering;108;"101;102;103";breakline
24;;Tillåtet;Ingen;Vid placering;107;"101;102;103";allowed
25;0,25;Krav;Flytta;Vid placering;"punkt+113;punkt+114";samma;ccmin
26;0,6;Krav;Varna;När symbolen lämnas;"punkt+113;punkt+114";samma;ccmax
27;0,25;Krav;Flytta;Vid placering;201;oframkomlig;gap
28;0,15;Krav;Flytta;Vid placering;202;202;gap
29;0,15;Krav;Flytta;Vid placering;206;oframkomlig;gap
30;0,15;Krav;Flytta;Vid placering;"punkt+208;punkt+209";samma;gap
31;1,2;Krav;Varna;När symbolen lämnas;"punkt+208;punkt+209";samma;ccmax
32;0,25;Krav;Flytta;Vid placering;punkt+210-212;samma;ccmin
33;0,6;Krav;Varna;När symbolen lämnas;punkt+210-212;samma;ccmax
34;0,4;Krav;Varna;Vid placering;521;-;width
35;;Krav;Varna;När symbolen lämnas;"punkt+113;punkt+114";samma;count=3
36;;Krav;Varna;När symbolen lämnas;punkt+210-212;samma;count=3
37;;Rekommendation;Varna;När symbolen lämnas;"punkt+208;punkt+209";samma;count=2
38;;Rekommendation;Flytta;Vid placering;punkt;punkt+annan-färg;nooverlap
39;;Tillåtet;Ingen;Vid placering;"punkt+101;punkt+103";"101;102;103";allowed
40;;Tillåtet;Ingen;Vid placering;512;"301;302;304;305;306;309;502;503;504;505;506;507;508;509;510";allowed
41;;Tillåtet;Ingen;Vid placering;519;"513;514;515;516;517;518;533;534";allowed
42;;Krav;Flytta;Vid placering;punkt;"yta+206;yta+301;yta+307;yta+521";notinside
43;;Krav;Varna;Vid placering;punkt+brun+!113+!114;"yta+113;yta+114";notinside
44;;Krav;Varna;Vid placering;punkt+svart+!208-212;yta+208-212;notinside
)CSV";


// ### Symbols ###

int isomNumber(const Symbol* symbol)
{
	return symbol ? symbol->getNumberComponent(0) : -1;
}

/// The colour group of a symbol, from the colour it is drawn in:
/// brun, svart, blå, grön, gul, lila. Falls back to the ISOM number.
QString colourGroup(const Symbol* symbol)
{
	if (symbol)
	{
		if (auto const* map_color = symbol->guessDominantColor())
		{
			QColor const& color = *map_color;
			auto const hue = color.hsvHueF() * 360;
			auto const saturation = color.hsvSaturationF();
			auto const value = color.valueF();
			if (value < 0.35 || saturation < 0.15 || hue < 0)
				return QStringLiteral("svart");
			if (hue < 10 || hue >= 345)
				return QStringLiteral("lila");  // red and magenta
			if (hue < 33)
				return QStringLiteral("brun");
			if (hue < 66)
				return QString::fromUtf8("gul");
			if (hue < 170)
				return QString::fromUtf8("grön");
			if (hue < 260)
				return QString::fromUtf8("blå");
			return QStringLiteral("lila");
		}
	}
	switch (isomNumber(symbol) / 100)
	{
	case 1:  return QStringLiteral("brun");
	case 2:  return QStringLiteral("svart");
	case 3:  return QString::fromUtf8("blå");
	case 4:  return QString::fromUtf8("grön");
	case 5:  return QStringLiteral("svart");
	default: return {};
	}
}

bool isImpassable(const Symbol* symbol)
{
	switch (isomNumber(symbol))
	{
	case 201: case 206: case 301: case 307: case 515:
	case 518: case 520: case 521: case 529:
		return true;
	default:
		return false;
	}
}

/// Course symbols, north lines, registration marks and the like are not checked.
bool isChecked(const Symbol* symbol)
{
	auto const number = isomNumber(symbol);
	return !(number == 601 || number == 602 || (number >= 700 && number < 800) || number >= 900);
}

bool isPointSymbol(const Symbol* symbol)
{
	return symbol->getType() == Symbol::Point;
}

bool isAreaSymbol(const Symbol* symbol)
{
	return symbol->getContainedTypes() & Symbol::Area;
}

bool isLineSymbol(const Symbol* symbol)
{
	return !isAreaSymbol(symbol) && (symbol->getContainedTypes() & Symbol::Line);
}

/// Half the width of the line drawn along a path (map mm).
double halfLineWidth(const Symbol* symbol)
{
	if (auto const* line = symbol->asLine())
		return 0.0005 * line->getLineWidth();
	auto result = 0.0;
	if (auto const* combined = symbol->asCombined())
	{
		for (int i = 0; i < combined->getNumParts(); ++i)
		{
			if (auto const* part = combined->getPart(i))
				result = std::max(result, halfLineWidth(part));
		}
	}
	return result;
}

/// The radius of a point object (map mm), from the extent of its symbol.
double pointRadius(const Object& object)
{
	auto const& extent = object.getExtent();
	return 0.5 * std::max(extent.width(), extent.height());
}


// ### Selectors ###

bool atomMatches(QString atom, const Symbol* symbol, const Symbol* other, const DistanceRule& rule);

bool selectorMatches(const QString& selector, const Symbol* symbol, const Symbol* other, const DistanceRule& rule)
{
	auto const alternatives = selector.split(QLatin1Char(';'), Qt::SkipEmptyParts);
	for (auto const& alternative : alternatives)
	{
		auto const atoms = alternative.split(QLatin1Char('+'), Qt::SkipEmptyParts);
		if (atoms.isEmpty())
			continue;
		if (std::all_of(atoms.begin(), atoms.end(), [&](const QString& atom) {
		                return atomMatches(atom, symbol, other, rule);
		            }))
			return true;
	}
	return false;
}

bool atomMatches(QString atom, const Symbol* symbol, const Symbol* other, const DistanceRule& rule)
{
	atom = atom.trimmed().toLower();
	if (atom.startsWith(QLatin1Char('!')))
		return !atomMatches(atom.mid(1), symbol, other, rule);
	
	auto const number = isomNumber(symbol);
	bool ok = false;
	auto const dash = atom.indexOf(QLatin1Char('-'));
	if (dash > 0)
	{
		auto const first = atom.left(dash).toInt(&ok);
		auto const last = ok ? atom.mid(dash + 1).toInt(&ok) : 0;
		if (ok)
			return number >= first && number <= last;
	}
	auto const value = atom.toInt(&ok);
	if (ok)
		return number == value;
	
	if (atom == QLatin1String("alla"))
		return true;
	if (atom == QLatin1String("punkt"))
		return isPointSymbol(symbol);
	if (atom == QLatin1String("linje"))
		return isLineSymbol(symbol);
	if (atom == QLatin1String("yta"))
		return isAreaSymbol(symbol);
	if (atom == QLatin1String("oframkomlig"))
		return isImpassable(symbol);
	if (atom == QLatin1String("samma"))
		return selectorMatches(rule.selector_a, symbol, other, rule);
	if (atom == QString::fromUtf8("samma-färg"))
		return !colourGroup(symbol).isEmpty() && colourGroup(symbol) == colourGroup(other);
	if (atom == QString::fromUtf8("annan-färg"))
		return colourGroup(symbol) != colourGroup(other);
	if (atom == QLatin1String("brun") || atom == QLatin1String("svart") || atom == QLatin1String("lila")
	    || atom == QLatin1String("gul") || atom == QString::fromUtf8("blå") || atom == QString::fromUtf8("grön"))
		return colourGroup(symbol) == atom;
	return false;  // "-" and unknown words never match
}

/**
 * True if every alternative of the selector names symbols by number
 * (or, for the second selector, "samma"), so that the rule is specific.
 */
bool namesSymbols(const QString& selector, bool count_same)
{
	auto const alternatives = selector.split(QLatin1Char(';'), Qt::SkipEmptyParts);
	if (alternatives.isEmpty())
		return false;
	return std::all_of(alternatives.begin(), alternatives.end(), [count_same](const QString& alternative) {
		auto const atoms = alternative.split(QLatin1Char('+'), Qt::SkipEmptyParts);
		return std::any_of(atoms.begin(), atoms.end(), [count_same](QString atom) {
			atom = atom.trimmed().toLower();
			if (count_same && atom == QLatin1String("samma"))
				return true;
			return !atom.isEmpty() && atom.at(0).isDigit();
		});
	});
}

bool ruleMatches(const DistanceRule& rule, const Symbol* a, const Symbol* b)
{
	auto const one_way = [&rule](const Symbol* x, const Symbol* y) {
		return selectorMatches(rule.selector_a, x, y, rule)
		       && selectorMatches(rule.selector_b, y, x, rule);
	};
	return one_way(a, b) || one_way(b, a);
}


// ### CSV ###

QStringList splitCsvLine(const QString& line, QChar delimiter)
{
	QStringList fields;
	QString field;
	bool quoted = false;
	for (int i = 0; i < line.size(); ++i)
	{
		auto const c = line.at(i);
		if (quoted)
		{
			if (c == QLatin1Char('"'))
			{
				if (i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"'))
				{
					field += c;
					++i;
				}
				else
				{
					quoted = false;
				}
			}
			else
			{
				field += c;
			}
		}
		else if (c == QLatin1Char('"'))
		{
			quoted = true;
		}
		else if (c == delimiter)
		{
			fields.append(field.trimmed());
			field.clear();
		}
		else
		{
			field += c;
		}
	}
	fields.append(field.trimmed());
	return fields;
}

QString normalized(QString text)
{
	text.replace(QChar(0x00A0), QLatin1Char(' '));
	return text.simplified().toLower();
}

}  // namespace



// ### DistanceRule ###

bool DistanceRule::permits() const
{
	return kind == Allowed || level == Permitted || action == NoAction;
}



// ### DistanceRules ###

DistanceRules DistanceRules::builtin()
{
	return fromCsv(QString::fromUtf8(builtin_rules_csv));
}

DistanceRules DistanceRules::fromCsv(const QString& text, QString* error)
{
	DistanceRules result;
	auto lines = text.split(QLatin1Char('\n'));
	
	// Find the header row and the delimiter.
	int header_index = -1;
	QChar delimiter = QLatin1Char(';');
	for (int i = 0; i < lines.size(); ++i)
	{
		auto const lower = normalized(lines[i]);
		if (lower.contains(QLatin1String("a-kod")) && lower.contains(QLatin1String("regel-kod")))
		{
			header_index = i;
			if (lines[i].count(QLatin1Char(';')) >= 3)
				delimiter = QLatin1Char(';');
			else if (lines[i].count(QLatin1Char('\t')) >= 3)
				delimiter = QLatin1Char('\t');
			else
				delimiter = QLatin1Char(',');
			break;
		}
	}
	if (header_index < 0)
	{
		if (error)
			*error = QStringLiteral("Regelfilen saknar kolumnerna A-kod och Regel-kod.");
		return result;
	}
	
	auto const header = splitCsvLine(lines[header_index], delimiter);
	auto column = [&header](auto predicate) {
		for (int i = 0; i < header.size(); ++i)
		{
			if (predicate(normalized(header[i])))
				return i;
		}
		return -1;
	};
	auto const col_nr     = column([](const QString& h) { return h == QLatin1String("nr"); });
	auto const col_mm     = column([](const QString& h) { return h.startsWith(QString::fromUtf8("mått mm (1:15")); });
	auto const col_level  = column([](const QString& h) { return h == QString::fromUtf8("nivå"); });
	auto const col_action = column([](const QString& h) { return h == QString::fromUtf8("appens åtgärd"); });
	auto const col_when   = column([](const QString& h) { return h == QLatin1String("kontrolleras"); });
	auto const col_a      = column([](const QString& h) { return h == QLatin1String("a-kod"); });
	auto const col_b      = column([](const QString& h) { return h == QLatin1String("b-kod"); });
	auto const col_kind   = column([](const QString& h) { return h == QLatin1String("regel-kod"); });
	if (col_mm < 0 || col_level < 0 || col_action < 0 || col_a < 0 || col_b < 0 || col_kind < 0)
	{
		if (error)
			*error = QString::fromUtf8("Regelfilen saknar någon av kolumnerna Mått mm (1:15 000), Nivå, Appens åtgärd, A-kod, B-kod eller Regel-kod.");
		return result;
	}
	
	auto const last_column = std::max({col_nr, col_mm, col_level, col_action, col_when, col_a, col_b, col_kind});
	for (int i = header_index + 1; i < lines.size(); ++i)
	{
		auto const fields = splitCsvLine(lines[i], delimiter);
		if (fields.size() <= last_column || fields[col_a].isEmpty() || fields[col_kind].isEmpty())
			continue;
		
		DistanceRule rule;
		rule.number = col_nr >= 0 ? fields[col_nr].toInt() : int(result.list.size()) + 1;
		
		auto mm_text = fields[col_mm];
		mm_text.replace(QLatin1Char(','), QLatin1Char('.'));
		rule.mm = mm_text.toDouble(&rule.has_mm);
		
		auto const level = normalized(fields[col_level]);
		if (level == QLatin1String("krav"))
			rule.level = DistanceRule::Required;
		else if (level == QString::fromUtf8("tillåtet"))
			rule.level = DistanceRule::Permitted;
		else
			rule.level = DistanceRule::Recommended;
		
		auto const action = normalized(fields[col_action]);
		if (action == QLatin1String("flytta"))
			rule.action = DistanceRule::Move;
		else if (action == QLatin1String("bryt linje"))
			rule.action = DistanceRule::BreakLine;
		else if (action == QLatin1String("ingen"))
			rule.action = DistanceRule::NoAction;
		else
			rule.action = DistanceRule::Warn;
		
		auto const when = col_when >= 0 ? normalized(fields[col_when]) : QString{};
		if (when.startsWith(QString::fromUtf8("när")))
			rule.when = DistanceRule::OnLeave;
		else if (when.contains(QLatin1String("slutgransk")))
			rule.when = DistanceRule::AtReview;
		else
			rule.when = DistanceRule::AtPlacement;
		
		auto const kind = normalized(fields[col_kind]);
		if (kind == QLatin1String("gap"))
			rule.kind = DistanceRule::Gap;
		else if (kind == QLatin1String("notouch"))
			rule.kind = DistanceRule::NoTouch;
		else if (kind == QLatin1String("nooverlap"))
			rule.kind = DistanceRule::NoOverlap;
		else if (kind == QLatin1String("notinside"))
			rule.kind = DistanceRule::NotInside;
		else if (kind == QLatin1String("ccmin"))
			rule.kind = DistanceRule::CcMin;
		else if (kind == QLatin1String("ccmax"))
			rule.kind = DistanceRule::CcMax;
		else if (kind == QLatin1String("allowed"))
			rule.kind = DistanceRule::Allowed;
		else if (kind.startsWith(QLatin1String("count=")))
		{
			rule.kind = DistanceRule::Count;
			rule.count = kind.mid(6).toInt();
		}
		else
			rule.kind = DistanceRule::Other;
		
		rule.selector_a = fields[col_a];
		rule.selector_b = fields[col_b];
		rule.specificity = (namesSymbols(rule.selector_a, false) ? 1 : 0)
		                   + (namesSymbols(rule.selector_b, true) ? 1 : 0);
		result.list.push_back(rule);
	}
	
	if (result.list.empty() && error)
		*error = QString::fromUtf8("Regelfilen innehåller inga regler.");
	return result;
}

DistanceRules DistanceRules::fromSettings(QString* error)
{
	auto const path = Settings::getInstance().getSetting(Settings::DistanceCheck_RulesFile).toString();
	if (!path.isEmpty())
	{
		QFile file(path);
		if (file.open(QIODevice::ReadOnly))
		{
			QString read_error;
			auto rules = fromCsv(QString::fromUtf8(file.readAll()), &read_error);
			if (!rules.isEmpty())
				return rules;
			if (error)
				*error = read_error;
		}
		else if (error)
		{
			*error = QString::fromUtf8("Regelfilen %1 kunde inte läsas.").arg(QFileInfo(path).fileName());
		}
	}
	return builtin();
}

double DistanceRules::maxDistance() const
{
	auto result = 0.0;
	for (auto const& rule : list)
	{
		if (rule.when == DistanceRule::AtPlacement && rule.has_mm)
			result = std::max(result, rule.mm);
	}
	return result;
}



// ### DistanceViolation ###

bool DistanceViolation::asksToMove() const
{
	return rule && rule->action == DistanceRule::Move;
}



// ### DistanceChecker ###

DistanceChecker::DistanceChecker(const Map& map, const DistanceRules& rules)
: map(map)
, rules(rules)
{
	auto const scale = double(map.getScaleDenominator());
	if (scale >= 5000 && scale < 15000)
		factor = 15000 / scale;
}

std::vector<const Object*> DistanceChecker::objectsNear(const MapCoordF& position, double radius) const
{
	std::vector<const Object*> result;
	QRectF const area(position.x() - radius, position.y() - radius, 2 * radius, 2 * radius);
	auto const* part = map.getCurrentPart();
	if (!part)
		return result;
	for (int i = 0; i < part->getNumObjects(); ++i)
	{
		auto const* object = part->getObject(i);
		auto const* symbol = object->getSymbol();
		if (!symbol || symbol->isHidden() || symbol->getType() == Symbol::Text || !isChecked(symbol))
			continue;
		if (object->getType() != Object::Point && object->getType() != Object::Path)
			continue;
		if (object->getExtent().intersects(area))
			result.push_back(object);
	}
	return result;
}

std::vector<DistanceViolation> DistanceChecker::check(const PointObject& candidate, const MapCoordF& position) const
{
	auto const radius = pointRadius(candidate) + (rules.maxDistance() + 1) * factor;
	return check(candidate, position, objectsNear(position, radius));
}

std::vector<const DistanceRule*> DistanceChecker::activeRules(const Symbol* symbol, const Symbol* other_symbol) const
{
	if (!isChecked(symbol) || !isChecked(other_symbol))
		return {};
	// The rules for this pair: only the most specific ones count.
	std::vector<const DistanceRule*> matching;
	auto specificity = -1;
	for (auto const& rule : rules.rules())
	{
		if (rule.when != DistanceRule::AtPlacement)
			continue;
		if (!rule.permits()
		    && rule.kind != DistanceRule::Gap && rule.kind != DistanceRule::NoTouch
		    && rule.kind != DistanceRule::NoOverlap && rule.kind != DistanceRule::CcMin)
			continue;
		if (!ruleMatches(rule, symbol, other_symbol))
			continue;
		if (rule.specificity > specificity)
		{
			matching.clear();
			specificity = rule.specificity;
		}
		if (rule.specificity == specificity)
			matching.push_back(&rule);
	}
	auto const permitted = std::any_of(matching.begin(), matching.end(), [](auto const* rule) { return rule->permits(); });
	if (permitted)
		matching.clear();
	
	// "Not inside" (an impassable area, a pattern area of the same colour)
	// is checked on its own, beside the distance rules,
	// unless a rule permits the pair (a bridge over water).
	auto const add_not_inside = [&]() {
		if (permitted)
			return;
		for (auto const& rule : rules.rules())
		{
			if (rule.when == DistanceRule::AtPlacement && rule.kind == DistanceRule::NotInside
			    && ruleMatches(rule, symbol, other_symbol))
				matching.push_back(&rule);
		}
	};
	if (matching.empty())
	{
		add_not_inside();
		return matching;
	}
	
	// "Must not touch" comes on top of the general gap, it doesn't replace it.
	if (!matching.empty()
	    && std::all_of(matching.begin(), matching.end(), [](auto const* rule) { return rule->kind == DistanceRule::NoTouch; }))
	{
		for (auto const& rule : rules.rules())
		{
			if (rule.when == DistanceRule::AtPlacement && rule.kind == DistanceRule::Gap
			    && !rule.permits() && rule.specificity < specificity
			    && ruleMatches(rule, symbol, other_symbol))
				matching.push_back(&rule);
		}
	}
	add_not_inside();
	return matching;
}

bool DistanceChecker::Footprint::contains(const QPointF& relative) const
{
	if (mask.isNull() || !rect.contains(relative))
		return false;
	auto const x = int((relative.x() - rect.left()) / rect.width() * mask.width());
	auto const y = int((relative.y() - rect.top()) / rect.height() * mask.height());
	if (x < 0 || y < 0 || x >= mask.width() || y >= mask.height())
		return false;
	return qAlpha(mask.pixel(x, y)) > 0;
}

DistanceChecker::Footprint DistanceChecker::footprintOf(const Map& map, const Object& object)
{
	Footprint result;
	auto const position = object.getType() == Object::Point ? object.asPoint()->getCoordF() : MapCoordF(object.getExtent().center());
	auto const extent = object.getExtent();
	if (!extent.isValid() || extent.width() <= 0 || extent.height() <= 0)
	{
		result.boundary.push_back(QPointF(0, 0));
		result.path.addEllipse(QPointF(0, 0), 0.05, 0.05);
		result.radius = 0.05;
		return result;
	}
	
	// Draw the object into a small image.
	auto const resolution = std::max(0.004, std::max(extent.width(), extent.height()) / 160);
	auto const width = std::max(1, int(std::ceil(extent.width() / resolution)));
	auto const height = std::max(1, int(std::ceil(extent.height() / resolution)));
	QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	{
		QPainter painter(&image);
		painter.scale(1 / resolution, 1 / resolution);
		painter.translate(-extent.left(), -extent.top());
		RenderConfig const config = { map, extent, 1 / resolution, RenderConfig::DisableAntialiasing, 1.0 };
		for (int c = 0; c < map.getNumColors(); ++c)
			object.renderables().draw(c, Qt::black, &painter, config);
	}
	
	result.mask = image;
	result.rect = QRectF(extent.left() - position.x(), extent.top() - position.y(),
	                     width * resolution, height * resolution);
	
	// The boundary pixels.
	auto filled = [&image](int x, int y) {
		return x >= 0 && y >= 0 && x < image.width() && y < image.height() && qAlpha(image.pixel(x, y)) > 0;
	};
	std::vector<QPointF> boundary;
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			if (!filled(x, y))
				continue;
			if (filled(x - 1, y) && filled(x + 1, y) && filled(x, y - 1) && filled(x, y + 1))
				continue;
			boundary.emplace_back(result.rect.left() + (x + 0.5) * resolution,
			                      result.rect.top() + (y + 0.5) * resolution);
		}
	}
	if (boundary.empty())
		boundary.emplace_back(0, 0);
	auto const step = std::max<std::size_t>(1, boundary.size() / 240);
	for (std::size_t i = 0; i < boundary.size(); i += step)
		result.boundary.push_back(boundary[i]);
	for (auto const& p : result.boundary)
		result.radius = std::max(result.radius, std::hypot(p.x(), p.y()) + resolution);
	
	// The outline as a path.
	QRegion const region(QBitmap::fromImage(image.createAlphaMask()));
	QPainterPath pixels;
	pixels.addRegion(region);
	QTransform transform;
	transform.translate(result.rect.left(), result.rect.top());
	transform.scale(resolution, resolution);
	result.path = transform.map(pixels).simplified();
	return result;
}

const DistanceChecker::Footprint& DistanceChecker::footprint(const Object& object) const
{
	auto found = footprints.find(&object);
	if (found == footprints.end())
		found = footprints.emplace(&object, footprintOf(map, object)).first;
	return found->second;
}

double DistanceChecker::gapTo(const Footprint& own, const MapCoordF& position, const Object& other, double limit) const
{
	auto const* other_symbol = other.getSymbol();
	if (other.getType() == Object::Point)
	{
		auto const& theirs = footprint(other);
		auto const other_position = other.asPoint()->getCoordF();
		auto const offset = QPointF(position.x() - other_position.x(), position.y() - other_position.y());
		auto const rough = std::hypot(offset.x(), offset.y()) - own.radius - theirs.radius;
		if (rough > limit)
			return rough;
		// Overlap?
		for (auto const& p : own.boundary)
		{
			if (theirs.contains(p + offset))
				return -0.01;
		}
		for (auto const& p : theirs.boundary)
		{
			if (own.contains(p - offset))
				return -0.01;
		}
		auto best = std::numeric_limits<double>::max();
		for (auto const& p : own.boundary)
		{
			auto const a = p + offset;
			for (auto const& q : theirs.boundary)
				best = std::min(best, (a.x() - q.x()) * (a.x() - q.x()) + (a.y() - q.y()) * (a.y() - q.y()));
		}
		return std::sqrt(best);
	}
	
	if (other.getType() == Object::Path)
	{
		auto const* path = other.asPath();
		auto const half_width = halfLineWidth(other_symbol);
		// Inside an area, only the distance to the outline counts here.
		// Being inside is the business of the "not inside" rules.
		auto const centre = std::sqrt(path->findClosestPointTo(position).distance_squared);
		auto const rough = centre - own.radius - half_width;
		if (rough > limit)
			return rough;
		auto best = std::numeric_limits<double>::max();
		for (auto const& p : own.boundary)
		{
			MapCoordF const q(position.x() + p.x(), position.y() + p.y());
			best = std::min(best, std::sqrt(path->findClosestPointTo(q).distance_squared));
		}
		return best - half_width;
	}
	return std::numeric_limits<double>::max();
}

bool DistanceChecker::isInside(const Footprint& own, const MapCoordF& position, const Object& other) const
{
	if (other.getType() != Object::Path || !isAreaSymbol(other.getSymbol()))
		return false;
	auto const* path = other.asPath();
	if (path->isPointInsideArea(position))
		return true;
	return std::any_of(own.boundary.begin(), own.boundary.end(), [&](const QPointF& p) {
		return path->isPointInsideArea(MapCoordF(position.x() + p.x(), position.y() + p.y()));
	});
}

std::vector<DistanceChecker::Zone> DistanceChecker::zones(const PointObject& candidate, const MapCoordF& position, double radius) const
{
	std::vector<Zone> result;
	auto const* symbol = candidate.getSymbol();
	if (!symbol)
		return result;
	auto const& own = footprint(candidate);
	for (auto const* other : objectsNear(position, radius))
	{
		auto const matching = activeRules(symbol, other->getSymbol());
		if (matching.empty())
			continue;
		Zone zone;
		zone.other = other;
		auto widen = 0.0;
		auto has_zone = false;
		auto centre_distance = 0.0;
		auto fill_area = false;
		for (auto const* rule : matching)
		{
			auto const required = (rule->has_mm ? rule->mm : 0) * factor;
			switch (rule->kind)
			{
			case DistanceRule::Gap:
				widen = std::max(widen, required);
				has_zone = true;
				break;
			case DistanceRule::NoTouch:
				widen = std::max(widen, 0.03 * factor);  // make it visible
				has_zone = true;
				break;
			case DistanceRule::NoOverlap:
				has_zone = true;  // the other symbol's own shape
				break;
			case DistanceRule::NotInside:
				fill_area = true;
				break;
			case DistanceRule::CcMin:
				if (other->getType() == Object::Point)
					centre_distance = std::max(centre_distance, required);
				break;
			default:
				continue;
			}
			if (rule->level == DistanceRule::Required)
				zone.required = true;
		}
		
		QPainterPath shape;
		shape.setFillRule(Qt::WindingFill);
		if (has_zone && other->getType() == Object::Point)
		{
			auto const p = other->asPoint()->getCoordF();
			auto outline = footprint(*other).path.translated(p.x(), p.y());
			QPainterPathStroker stroker;
			stroker.setWidth(2 * widen);
			stroker.setCapStyle(Qt::RoundCap);
			stroker.setJoinStyle(Qt::RoundJoin);
			shape.addPath(outline);
			shape.addPath(stroker.createStroke(outline));
		}
		else if (has_zone && other->getType() == Object::Path)
		{
			QPainterPath line;
			for (auto const& part : other->asPath()->parts())
			{
				auto first = true;
				for (auto const& pc : part.path_coords)
				{
					if (first)
						line.moveTo(pc.pos);
					else
						line.lineTo(pc.pos);
					first = false;
				}
				if (part.isClosed())
					line.closeSubpath();
			}
			QPainterPathStroker stroker;
			stroker.setWidth(2 * (halfLineWidth(other->getSymbol()) + widen));
			stroker.setCapStyle(Qt::RoundCap);
			stroker.setJoinStyle(Qt::RoundJoin);
			shape.addPath(stroker.createStroke(line));
		}
		if (fill_area && other->getType() == Object::Path)
		{
			// The area itself: the new symbol must not lie inside it.
			QPainterPath area;
			for (auto const& part : other->asPath()->parts())
			{
				auto first = true;
				for (auto const& pc : part.path_coords)
				{
					if (first)
						area.moveTo(pc.pos);
					else
						area.lineTo(pc.pos);
					first = false;
				}
				area.closeSubpath();
			}
			area.setFillRule(Qt::OddEvenFill);
			shape.addPath(area);
		}
		if (centre_distance > 0)
		{
			// Centre to centre: the zone for the edge of the new symbol.
			auto const p = other->asPoint()->getCoordF();
			auto const r = std::max(0.0, centre_distance - own.radius);
			shape.addEllipse(QPointF(p.x(), p.y()), r, r);
		}
		if (!shape.isEmpty())
		{
			zone.shape = shape;
			result.push_back(zone);
		}
	}
	return result;
}

std::vector<DistanceViolation> DistanceChecker::check(const PointObject& candidate, const MapCoordF& position, const std::vector<const Object*>& nearby) const
{
	std::vector<DistanceViolation> result;
	auto const* symbol = candidate.getSymbol();
	if (!symbol)
		return result;
	auto const& own = footprint(candidate);
	
	for (auto const* other : nearby)
	{
		auto const* other_symbol = other->getSymbol();
		auto const matching = activeRules(symbol, other_symbol);
		if (matching.empty())
			continue;
		
		// The geometry.
		auto limit = 0.0;
		for (auto const* rule : matching)
			limit = std::max(limit, (rule->has_mm ? rule->mm : 0) * factor);
		auto const gap = gapTo(own, position, *other, limit + 0.01);
		auto centre_distance = -1.0;
		if (other->getType() == Object::Point)
			centre_distance = std::sqrt(position.distanceSquaredTo(other->asPoint()->getCoordF()));
		
		// The worst broken rule.
		DistanceViolation worst;
		for (auto const* rule : matching)
		{
			auto const required = rule->mm * factor;
			auto actual = 0.0;
			auto broken = false;
			switch (rule->kind)
			{
			case DistanceRule::Gap:
				actual = gap;
				broken = rule->has_mm && gap < required - 0.0001;
				break;
			case DistanceRule::NoTouch:
				actual = gap;
				broken = gap <= 0.0001;
				break;
			case DistanceRule::NoOverlap:
				actual = gap;
				broken = gap < 0;
				break;
			case DistanceRule::NotInside:
				actual = -0.01;
				broken = isInside(own, position, *other);
				break;
			case DistanceRule::CcMin:
				actual = centre_distance;
				broken = centre_distance >= 0 && rule->has_mm && centre_distance < required - 0.0001;
				break;
			default:
				break;
			}
			if (!broken)
				continue;
			auto const better = !worst.rule
			                    || (rule->level == DistanceRule::Required && worst.rule->level != DistanceRule::Required)
			                    || (rule->level == worst.rule->level && required - actual > worst.required * factor - worst.actual * factor);
			if (better)
			{
				worst.other = other;
				worst.rule = rule;
				worst.actual = actual / factor;
				worst.required = rule->mm;
			}
		}
		if (worst.rule)
			result.push_back(worst);
	}
	
	std::sort(result.begin(), result.end(), [](const DistanceViolation& a, const DistanceViolation& b) {
		if (a.rule->level != b.rule->level)
			return a.rule->level < b.rule->level;
		return (a.required - a.actual) > (b.required - b.actual);
	});
	return result;
}

bool DistanceChecker::findPosition(const PointObject& candidate, const MapCoordF& position, double max_move, MapCoordF& result) const
{
	auto const reach = max_move * factor;
	auto const step = 0.02 * factor;
	auto const nearby = objectsNear(position, reach + pointRadius(candidate) + (rules.maxDistance() + 1) * factor);
	
	auto blocks = [](const std::vector<DistanceViolation>& violations) {
		return std::any_of(violations.begin(), violations.end(), [](auto const& v) { return v.asksToMove(); });
	};
	
	if (!blocks(check(candidate, position, nearby)))
	{
		result = position;
		return true;
	}
	
	auto const pi = std::acos(-1.0);
	for (auto distance = step; distance <= reach + 0.0001; distance += step)
	{
		auto const steps = std::max(12, std::min(96, int(std::ceil(2 * pi * distance / step))));
		auto best_count = std::numeric_limits<std::size_t>::max();
		for (int i = 0; i < steps; ++i)
		{
			auto const angle = 2 * pi * i / steps;
			MapCoordF const position_i(position.x() + distance * std::cos(angle),
			                           position.y() + distance * std::sin(angle));
			auto const violations = check(candidate, position_i, nearby);
			if (blocks(violations))
				continue;
			// Prefer a position which breaks no other rule either.
			if (violations.size() < best_count)
			{
				best_count = violations.size();
				result = position_i;
			}
		}
		if (best_count != std::numeric_limits<std::size_t>::max())
			return true;
	}
	return false;
}

QString DistanceChecker::describePair(const Symbol* symbol, const Symbol* other) const
{
	auto const matching = activeRules(symbol, other);
	if (matching.empty())
	{
		// Permitted, or no rule at all?
		for (auto const& rule : rules.rules())
		{
			if (rule.when == DistanceRule::AtPlacement && rule.permits() && ruleMatches(rule, symbol, other))
				return QString::fromUtf8("tillåtet (%1)").arg(rule.number);
		}
		return {};
	}
	QStringList parts;
	for (auto const* rule : matching)
	{
		QString text;
		auto const level = rule->level == DistanceRule::Required ? QStringLiteral("krav") : QStringLiteral("rek");
		QLocale const locale(QLocale::Swedish, QLocale::Sweden);
		switch (rule->kind)
		{
		case DistanceRule::Gap:
			text = QStringLiteral("%1 %2").arg(level, locale.toString(rule->mm, 'f', 2));
			break;
		case DistanceRule::NoTouch:
			text = QString::fromUtf8("%1 rör ej").arg(level);
			break;
		case DistanceRule::NoOverlap:
			text = QString::fromUtf8("%1 ej överlapp").arg(level);
			break;
		case DistanceRule::NotInside:
			text = QStringLiteral("%1 ej inne i").arg(level);
			break;
		case DistanceRule::CcMin:
			text = QStringLiteral("%1 mitt %2").arg(level, locale.toString(rule->mm, 'f', 2));
			break;
		default:
			continue;
		}
		parts.append(text + QStringLiteral(" (%1)").arg(rule->number));
	}
	return parts.join(QStringLiteral(" + "));
}

QString DistanceChecker::describe(const std::vector<DistanceViolation>& violations)
{
	QStringList lines;
	QLocale const locale(QLocale::Swedish, QLocale::Sweden);
	auto const mm = [&locale](double value) {
		return locale.toString(std::max(0.0, value), 'f', 2);
	};
	for (auto const& v : violations)
	{
		auto const* symbol = v.other->getSymbol();
		auto const name = QStringLiteral("%1 (%2)").arg(symbol->getPlainTextName(), symbol->getNumberAsString());
		QString line;
		switch (v.rule->kind)
		{
		case DistanceRule::NoTouch:
			line = QString::fromUtf8("Rör %1 – får inte röra").arg(name);
			break;
		case DistanceRule::CcMin:
			line = QString::fromUtf8("För nära %1: %2 mm mitt–mitt – krav %3 mm").arg(name, mm(v.actual), mm(v.required));
			break;
		case DistanceRule::NoOverlap:
			line = QString::fromUtf8("Överlappar %1 – får ta i men inte överlappa").arg(name);
			break;
		case DistanceRule::NotInside:
			if (v.rule->action == DistanceRule::Move)
				line = QString::fromUtf8("Ligger inne i %1 – flytta ut").arg(name);
			else
				line = QString::fromUtf8("Ligger inne i %1 – klipp ett hål i ytan").arg(name);
			break;
		default:
			if (v.actual < 0)
				line = QString::fromUtf8("Överlappar %1 – krav %2 mm").arg(name, mm(v.required));
			else
				line = QString::fromUtf8("För nära %1: %2 mm – krav %3 mm").arg(name, mm(v.actual), mm(v.required));
		}
		if (v.rule->action == DistanceRule::BreakLine)
			line += QStringLiteral(" (bryt linjen)");
		line += QStringLiteral(" [regel %1, %2]").arg(v.rule->number)
		        .arg(v.rule->level == DistanceRule::Required ? QStringLiteral("krav") : QStringLiteral("rekommendation"));
		lines.append(line);
	}
	return lines.join(QLatin1Char('\n'));
}


}  // namespace OpenOrienteering
