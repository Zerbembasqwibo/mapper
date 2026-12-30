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

#ifndef OPENORIENTEERING_DISTANCE_CHECK_H
#define OPENORIENTEERING_DISTANCE_CHECK_H

#include <memory>
#include <unordered_map>
#include <vector>

#include <QImage>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>

#include "core/map_coord.h"

namespace OpenOrienteering {

class Map;
class Object;
class PointObject;
class Symbol;


/**
 * One minimum-distance rule, as one row of the rules table
 * (ISOM 2017-2, "Avståndsregler").
 *
 * Distances are given in millimeters on a map at 1:15 000.
 */
struct DistanceRule
{
	enum Kind   { Gap, NoTouch, NoOverlap, NotInside, CcMin, CcMax, Count, Allowed, Other };
	enum Level  { Required, Recommended, Permitted };
	enum Action { Move, BreakLine, Warn, NoAction };
	enum When   { AtPlacement, OnLeave, AtReview };

	int number = 0;
	double mm = 0;          ///< Required distance (ISOM mm at 1:15 000).
	bool has_mm = false;
	int count = 0;          ///< For Kind::Count.
	Kind kind = Other;
	Level level = Recommended;
	Action action = Warn;
	When when = AtPlacement;
	QString selector_a;
	QString selector_b;
	int specificity = 0;    ///< Rules naming symbols take precedence over general rules.

	/// True if this rule removes any requirement for the matching pair.
	bool permits() const;
};


/**
 * The set of rules in use.
 */
class DistanceRules
{
public:
	/// The rules built into the program (ISOM 2017-2, Revision 6).
	static DistanceRules builtin();

	/**
	 * Reads rules from CSV text, as exported from the rules table.
	 *
	 * The header row is found by its column names (Nr, Mått mm (1:15 000),
	 * Nivå, Appens åtgärd, Kontrolleras, A-kod, B-kod, Regel-kod).
	 * Semicolon, tab and comma are accepted as delimiters, and decimal
	 * commas are accepted for numbers.
	 */
	static DistanceRules fromCsv(const QString& text, QString* error = nullptr);

	/**
	 * Returns the rules from the file configured in the settings,
	 * or the built-in rules if no file is configured or it cannot be read.
	 */
	static DistanceRules fromSettings(QString* error = nullptr);

	const std::vector<DistanceRule>& rules() const { return list; }

	bool isEmpty() const { return list.empty(); }

	/// The largest distance used by any rule checked at placement (ISOM mm).
	double maxDistance() const;

private:
	std::vector<DistanceRule> list;
};


/**
 * A rule broken by a new object.
 */
struct DistanceViolation
{
	const Object* other = nullptr;
	const DistanceRule* rule = nullptr;
	double actual = 0;     ///< ISOM mm at 1:15 000 (negative: overlap)
	double required = 0;   ///< ISOM mm at 1:15 000

	/// True if the rule asks for the new object to be moved.
	bool asksToMove() const;
};


/**
 * Checks the distance from a new point object to the objects nearby.
 */
class DistanceChecker
{
public:
	DistanceChecker(const Map& map, const DistanceRules& rules);

	/**
	 * The factor from ISOM mm (1:15 000) to map mm.
	 *
	 * Maps between 1:5 000 and 1:15 000 are taken as enlarged ISOM maps.
	 */
	double scaleFactor() const { return factor; }

	/**
	 * Returns the rules which a point object would break at the given position.
	 */
	std::vector<DistanceViolation> check(const PointObject& candidate, const MapCoordF& position) const;

	/**
	 * Looks for the nearest position, at most max_move ISOM mm away,
	 * where no rule asking to move the object is broken.
	 *
	 * Returns false if there is no such position.
	 */
	bool findPosition(const PointObject& candidate, const MapCoordF& position, double max_move, MapCoordF& result) const;

	/**
	 * A protective zone around an existing object: the centre of the new
	 * point object must stay outside.
	 */
	struct Zone
	{
		const Object* other = nullptr;
		QPainterPath shape;    ///< map mm: the edge of the new symbol must stay outside
		bool required = false; ///< from a required rule (else recommended)
	};
	
	/**
	 * The shape of a point object as drawn, relative to its position.
	 */
	struct Footprint
	{
		std::vector<QPointF> boundary;  ///< map mm, relative to the position
		QImage mask;                    ///< drawn pixels
		QRectF rect;                    ///< the mask's area, relative to the position
		QPainterPath path;              ///< the outline, relative to the position
		double radius = 0;              ///< largest distance of the boundary from the position
		
		bool contains(const QPointF& relative) const;
	};
	
	/// Returns the footprint of a point object (computed from its renderables).
	static Footprint footprintOf(const Map& map, const Object& object);
	
	/**
	 * Returns the zones of the objects within radius (map mm) of position,
	 * for a new point object like candidate.
	 */
	std::vector<Zone> zones(const PointObject& candidate, const MapCoordF& position, double radius) const;
	
	/**
	 * A short text describing the requirement for a new symbol next to another
	 * (for checking the rules, e.g. "krav 0,15 (1)", "tillåtet (4)"); empty if no rule.
	 */
	QString describePair(const Symbol* symbol, const Symbol* other) const;
	
	/**
	 * A text for the user, in Swedish, describing the violations.
	 */
	static QString describe(const std::vector<DistanceViolation>& violations);

private:
	/// The rules which apply to the pair, after precedence; empty if none or if permitted.
	std::vector<const DistanceRule*> activeRules(const Symbol* symbol, const Symbol* other_symbol) const;
	
	std::vector<const Object*> objectsNear(const MapCoordF& position, double radius) const;

	std::vector<DistanceViolation> check(const PointObject& candidate, const MapCoordF& position, const std::vector<const Object*>& nearby) const;

	const Footprint& footprint(const Object& object) const;
	
	/// The gap between the candidate at position and the other object (map mm), exact up to limit.
	double gapTo(const Footprint& own, const MapCoordF& position, const Object& other, double limit) const;
	/// True if any part of the new symbol lies inside the area object.
	bool isInside(const Footprint& own, const MapCoordF& position, const Object& other) const;
	
	const Map& map;
	const DistanceRules& rules;
	double factor = 1;
	mutable std::unordered_map<const Object*, Footprint> footprints;
};


}  // namespace OpenOrienteering

#endif
