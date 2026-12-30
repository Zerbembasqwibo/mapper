#include "distance_check_t.h"

#include <cmath>
#include <memory>

#include <QtTest>

#include "global.h"
#include "core/map.h"
#include "core/map_color.h"
#include "core/map_coord.h"
#include "core/objects/object.h"
#include "core/symbols/line_symbol.h"
#include "core/symbols/point_symbol.h"
#include "tools/distance_check.h"
#include "tools/draw_point_tool.h"
#include "tools/edit_point_tool.h"
#include "core/map_part.h"
#include "core/map_view.h"
#include "undo/undo_manager.h"
#include "gui/main_window.h"
#include "gui/map/map_editor.h"
#include "gui/map/map_widget.h"
#include "gui/widgets/symbol_widget.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPushButton>

using namespace OpenOrienteering;

namespace {

struct TestMap
{
	std::unique_ptr<Map> owned{new Map()};
	Map& map = *owned;
	MapColor* black;
	MapColor* brown;
	PointSymbol* stone;
	PointSymbol* knoll_dot;
	PointSymbol* depression;
	LineSymbol* cliff;
	LineSymbol* contour;
	LineSymbol* form_line;
	PointSymbol* knoll;
	PointSymbol* stony_dot;
	
	explicit TestMap(unsigned scale = 15000)
	{
		map.setScaleDenominator(scale);
		black = new MapColor(QStringLiteral("Black"), 0);
		brown = new MapColor(QStringLiteral("Brown"), 1);
		map.addColor(black, 0);
		map.addColor(brown, 1);
		auto const f = scale < 15000 ? 15000.0 / scale : 1.0;
		stone = point(204, black, int(200 * f));
		knoll_dot = point(113, brown, int(100 * f));
		depression = point(111, brown, int(300 * f));
		cliff = line(202, black, int(250 * f));
		contour = line(101, brown, int(140 * f));
		form_line = line(103, brown, int(140 * f));
		knoll = point(109, brown, int(250 * f));
		stony_dot = point(210, black, int(70 * f));
	}
	
	PointSymbol* point(int number, MapColor* color, int radius)
	{
		auto* s = new PointSymbol();
		s->setNumberComponent(0, number);
		s->setInnerColor(color);
		s->setInnerRadius(radius);
		map.addSymbol(s, map.getNumSymbols());
		return s;
	}
	
	LineSymbol* line(int number, MapColor* color, int width)
	{
		auto* s = new LineSymbol();
		s->setNumberComponent(0, number);
		s->setColor(color);
		s->setLineWidth(0.001 * width);
		map.addSymbol(s, map.getNumSymbols());
		return s;
	}
	
	void addLine(const Symbol* symbol, double y)
	{
		auto* o = new PathObject(symbol, MapCoordVector{ MapCoord(-20.0, y), MapCoord(20.0, y) });
		map.addObject(o);
		o->update();
	}
	
	void addPoint(const Symbol* symbol, double x, double y)
	{
		auto* o = new PointObject(symbol);
		o->setPosition(MapCoordF(x, y));
		map.addObject(o);
		o->update();
	}
	
	std::unique_ptr<PointObject> candidate(const Symbol* symbol, double x, double y)
	{
		auto o = std::make_unique<PointObject>(symbol);
		o->setPosition(MapCoordF(x, y));
		o->update();
		return o;
	}
};

}  // namespace


DistanceCheckTest::DistanceCheckTest(QObject* parent) : QObject(parent) {}

void DistanceCheckTest::initTestCase()
{
	doStaticInitializations();
}

void DistanceCheckTest::builtinRules()
{
	auto const rules = DistanceRules::builtin();
	QCOMPARE(int(rules.rules().size()), 37);
	auto const& r2 = rules.rules()[1];
	QCOMPARE(r2.number, 2);
	QCOMPARE(r2.selector_a, QStringLiteral("204;205"));
	QCOMPARE(r2.specificity, 1);
	QCOMPARE(rules.rules()[24].kind, DistanceRule::CcMin);
	QCOMPARE(rules.rules()[24].specificity, 2);
	QCOMPARE(rules.rules()[34].kind, DistanceRule::Count);
	QCOMPARE(rules.rules()[34].count, 3);
	QCOMPARE(rules.rules()[25].when, DistanceRule::OnLeave);
}

void DistanceCheckTest::csvWithTitleRowsAndCommas()
{
	auto const text = QString::fromUtf8(
	    "Avståndsregler,,,\n"
	    "\n"
	    "Nr,Symbol A,Mått mm (1:15\xc2\xa0" "000),Mått mm (1:10 000),Nivå,Appens åtgärd,Kontrolleras,A-kod,B-kod,Regel-kod\n"
	    "1,Sten,\"0,15\",\"0,225\",Krav,Flytta,Vid placering,\"204;205\",punkt,gap\n");
	QString error;
	auto const rules = DistanceRules::fromCsv(text, &error);
	QVERIFY2(!rules.isEmpty(), qPrintable(error));
	QCOMPARE(rules.rules()[0].mm, 0.15);
	QCOMPARE(rules.rules()[0].level, DistanceRule::Required);
	QCOMPARE(rules.rules()[0].action, DistanceRule::Move);
}

void DistanceCheckTest::stoneNearCliffWarns()
{
	TestMap t;
	t.addLine(t.cliff, 0);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	
	auto far = t.candidate(t.stone, 0, 1.0);
	QVERIFY(checker.check(*far, far->getCoordF()).empty());
	
	auto near = t.candidate(t.stone, 0, 0.4);  // gap 0.4 - 0.125 - 0.2 = 0.075
	auto const v = checker.check(*near, near->getCoordF());
	QCOMPARE(int(v.size()), 1);
	QCOMPARE(v[0].rule->number, 2);
	QVERIFY(v[0].asksToMove());  // a recommendation, but a new place is proposed
	QVERIFY(std::abs(v[0].actual - 0.075) < 0.01);
}

void DistanceCheckTest::stoneNearContourIsAllowed()
{
	TestMap t;
	t.addLine(t.contour, 0);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	auto stone = t.candidate(t.stone, 0, 0.1);  // overlaps the contour
	QVERIFY(checker.check(*stone, stone->getCoordF()).empty());
}

void DistanceCheckTest::stonesOnTopOfEachOtherAreMoved()
{
	TestMap t;
	t.addPoint(t.stone, 0, 0);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	auto stone = t.candidate(t.stone, 0.05, 0);
	auto const v = checker.check(*stone, stone->getCoordF());
	QCOMPARE(int(v.size()), 1);
	QCOMPARE(v[0].rule->number, 1);
	QVERIFY(v[0].asksToMove());
	MapCoordF moved;
	QVERIFY(checker.findPosition(*stone, stone->getCoordF(), 0.5, moved));
	auto const gap = std::sqrt(moved.distanceSquaredTo(MapCoordF(0, 0))) - 0.4;
	QVERIFY2(gap >= 0.15 - 0.0001, qPrintable(QString::number(gap)));
}

void DistanceCheckTest::brokenGroundDotsAreMovedApart()
{
	TestMap t;
	t.addPoint(t.knoll_dot, 0, 0);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	auto dot = t.candidate(t.knoll_dot, 0.15, 0);
	auto const v = checker.check(*dot, dot->getCoordF());
	QCOMPARE(int(v.size()), 1);
	QCOMPARE(v[0].rule->number, 25);
	QVERIFY(v[0].asksToMove());
	
	MapCoordF moved;
	QVERIFY(checker.findPosition(*dot, dot->getCoordF(), 0.5, moved));
	auto const cc = std::sqrt(moved.distanceSquaredTo(MapCoordF(0, 0)));
	QVERIFY2(cc >= 0.25 - 0.0001, qPrintable(QString::number(cc)));
	QVERIFY(cc < 0.30);
}

void DistanceCheckTest::depressionMustNotTouchContour()
{
	TestMap t;
	t.addLine(t.contour, 0);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	auto dep = t.candidate(t.depression, 0, 0.2);  // radius 0.3 + 0.07 > 0.2
	auto const v = checker.check(*dep, dep->getCoordF());
	QCOMPARE(int(v.size()), 1);
	QCOMPARE(v[0].rule->number, 20);
	MapCoordF moved;
	QVERIFY(checker.findPosition(*dep, dep->getCoordF(), 0.5, moved));
	QVERIFY(checker.check(*dep, moved).empty());
	QVERIFY(std::abs(moved.y()) > 0.36);
}

void DistanceCheckTest::sameRulesForContourAndFormLine()
{
	for (int which = 0; which < 2; ++which)
	{
		TestMap t;
		t.addLine(which == 0 ? t.contour : t.form_line, 0);
		auto const rules = DistanceRules::builtin();
		DistanceChecker const checker(t.map, rules);
		// Knoll radius 0.25, half line width 0.07: a gap of 0.08 mm, not touching.
		auto knoll = t.candidate(t.knoll, 0, 0.4);
		auto const v = checker.check(*knoll, knoll->getCoordF());
		QVERIFY2(v.size() == 1, which == 0 ? "contour" : "form line");
		QVERIFY(v[0].asksToMove());
		QCOMPARE(v[0].rule->number, 3);  // the general 0.15 mm applies besides "must not touch"
		// Touching: the required rule.
		auto touching = t.candidate(t.knoll, 0, 0.2);
		auto const w = checker.check(*touching, touching->getCoordF());
		QCOMPARE(int(w.size()), 1);
		QCOMPARE(w[0].rule->number, 19);
		// The zone is as wide as for any other line.
		auto const zones = checker.zones(*knoll, knoll->getCoordF(), 3.0);
		QCOMPARE(int(zones.size()), 1);
		QVERIFY(zones[0].shape.contains(QPointF(0, 0.2)));
		QVERIFY(!zones[0].shape.contains(QPointF(0, 0.25)));
		// A stone may lie on both.
		auto stone = t.candidate(t.stone, 0, 0);
		QVERIFY(checker.check(*stone, stone->getCoordF()).empty());
	}
}

void DistanceCheckTest::patternDotsDoNotWarnAgainstOtherSymbols()
{
	TestMap t;
	t.addPoint(t.knoll, 0, 0);
	t.addLine(t.cliff, 0.5);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	auto dot = t.candidate(t.stony_dot, 0.27, 0);  // close to the knoll
	QVERIFY(checker.check(*dot, dot->getCoordF()).empty());
	auto near_line = t.candidate(t.stony_dot, 0, 0.4);
	QVERIFY(checker.check(*near_line, near_line->getCoordF()).empty());
	// And a knoll placed next to a stony ground dot.
	t.addPoint(t.stony_dot, 2, 0);
	auto knoll = t.candidate(t.knoll, 2.3, 0);
	QVERIFY(checker.check(*knoll, knoll->getCoordF()).empty());
}

void DistanceCheckTest::shapeIsMeasuredNotCentre()
{
	TestMap t;
	t.addLine(t.contour, 0);
	// A pit whose drawing lies 0.5 mm above its position, like a V with the point at its tip.
	auto* dot = new PointSymbol();
	dot->setInnerColor(t.brown);
	dot->setInnerRadius(150);
	auto* element = new PointObject(dot);
	element->setPosition(MapCoordF(0, -0.5));
	auto* pit = new PointSymbol();
	pit->setNumberComponent(0, 112);
	pit->addElement(0, element, dot);
	t.map.addSymbol(pit, t.map.getNumSymbols());
	
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	// Position 0.4 mm below the contour, but the drawing overlaps it.
	auto below = t.candidate(pit, 0, 0.4);
	auto const v = checker.check(*below, below->getCoordF());
	QCOMPARE(int(v.size()), 1);
	QCOMPARE(v[0].rule->number, 21);
	// Position 0.4 mm above the contour: the drawing is far away.
	auto above = t.candidate(pit, 0, -0.4);
	QVERIFY(checker.check(*above, above->getCoordF()).empty());
}

void DistanceCheckTest::zonesAroundObjects()
{
	TestMap t;
	t.addLine(t.cliff, 0);
	t.addLine(t.contour, 2);
	t.addPoint(t.stone, 1, 1);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	auto stone = t.candidate(t.stone, 0, 0.5);
	auto const zones = checker.zones(*stone, stone->getCoordF(), 3.0);
	// The cliff and the other stone, but not the contour (allowed).
	QCOMPARE(int(zones.size()), 2);
	for (auto const& zone : zones)
	{
		if (zone.other->getType() == Object::Point)
		{
			// Stone (radius 0.2) plus 0.15 mm: the edge of the new stone must stay outside.
			QVERIFY(zone.shape.contains(QPointF(1.3, 1)));
			QVERIFY(!zone.shape.contains(QPointF(1.4, 1)));
			QVERIFY(zone.required);
		}
		else
		{
			// Cliff (half width 0.125) plus 0.15 mm.
			QVERIFY(zone.shape.contains(QPointF(0.5, 0.25)));
			QVERIFY(!zone.shape.contains(QPointF(0.5, 0.3)));
			QVERIFY(!zone.required);
		}
	}
}

void DistanceCheckTest::enlargedMapScalesDistances()
{
	TestMap t(10000);
	t.addLine(t.cliff, 0);
	auto const rules = DistanceRules::builtin();
	DistanceChecker const checker(t.map, rules);
	QCOMPARE(checker.scaleFactor(), 1.5);
	// At 1:10 000 everything is 1.5 times larger: the same layout scaled.
	auto near = t.candidate(t.stone, 0, 0.6);
	auto const v = checker.check(*near, near->getCoordF());
	QCOMPARE(int(v.size()), 1);
	QVERIFY(std::abs(v[0].actual - 0.075) < 0.01);  // reported in ISOM mm
}

/*
 * We select a non-standard QPA because we don't need a real GUI window.
 */
#ifndef Q_OS_MACOS
namespace  {
	auto const Q_DECL_UNUSED qpa_selected = qputenv("QT_QPA_PLATFORM", "offscreen");  // clazy:exclude=non-pod-global-static
}
#endif

void DistanceCheckTest::proposalInEditor()
{
	auto* t = new TestMap();  // the map goes to the editor
	t->addLine(t->cliff, 1.0);
	t->addPoint(t->stone, 0, 0);
	auto* map = t->owned.release();  // the editor owns the map
	
	auto* window = new MainWindow();
	auto* editor = new MapEditorController(MapEditorController::MapEditor, map);
	window->setController(editor);
	window->resize(900, 700);
	window->show();
	auto* map_widget = editor->getMainWidget();
	map_widget->getMapView()->setZoom(24);
	map_widget->getMapView()->setCenter(MapCoord(0.0, 0.5));
	QApplication::processEvents();
	
	editor->getSymbolWidget()->selectSingleSymbol(t->stone);
	editor->setTool(new DrawPointTool(editor, nullptr));
	QApplication::processEvents();
	
	auto const click = map_widget->mapToViewport(MapCoordF(0.1, 0.0)).toPoint();
	QMouseEvent move(QEvent::MouseMove, click, map_widget->mapToGlobal(click), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
	QApplication::sendEvent(map_widget, &move);
	QApplication::processEvents();
	auto const out = qEnvironmentVariable("DISTANCE_CHECK_SHOTS");
	if (!out.isEmpty())
		map_widget->grab().save(out + QStringLiteral("/zones.png"));
	
	auto* part = map->getCurrentPart();
	QCOMPARE(part->getNumObjects(), 2);
	QTest::mouseClick(map_widget, Qt::LeftButton, {}, click);
	QApplication::processEvents();
	QCOMPARE(part->getNumObjects(), 3);
	auto* added = part->getObject(2)->asPoint();
	QVERIFY(std::abs(added->getCoordF().x() - 0.1) < 0.01);  // not moved yet
	
	QPushButton* move_button = nullptr;
	for (auto* button : map_widget->findChildren<QPushButton*>())
	{
		if (button->text() == QString::fromUtf8("Flytta") && button->isVisible())
			move_button = button;
	}
	QVERIFY(move_button);
	if (!out.isEmpty())
		map_widget->grab().save(out + QStringLiteral("/proposal.png"));
	
	QTest::mouseClick(move_button, Qt::LeftButton);
	QApplication::processEvents();
	auto const d = std::sqrt(added->getCoordF().distanceSquaredTo(MapCoordF(0, 0)));
	QVERIFY2(d - 0.4 >= 0.15 - 0.001, qPrintable(QString::number(d)));
	if (!out.isEmpty())
		map_widget->grab().save(out + QStringLiteral("/moved.png"));
	
	// Undo puts it back where the user clicked.
	map->undoManager().undo();
	QApplication::processEvents();
	added = part->getObject(2)->asPoint();
	QVERIFY(std::abs(added->getCoordF().x() - 0.1) < 0.01);
	
	editor->setTool(nullptr);
	window->deleteLater();
	QApplication::processEvents();
}

void DistanceCheckTest::pointTypesWithSpaceClick()
{
	auto* t = new TestMap();
	t->addLine(t->cliff, 0);
	auto* map = t->owned.release();
	auto* line = map->getCurrentPart()->getObject(0)->asPath();
	
	auto* window = new MainWindow();
	auto* editor = new MapEditorController(MapEditorController::MapEditor, map);
	window->setController(editor);
	window->resize(900, 700);
	window->show();
	auto* map_widget = editor->getMainWidget();
	map_widget->getMapView()->setZoom(4);
	map_widget->getMapView()->setCenter(MapCoord(20.0, 0.0));
	QApplication::processEvents();
	
	map->addObjectToSelection(line, true);
	editor->setTool(new EditPointTool(editor, nullptr));
	QApplication::processEvents();
	
	auto const end_point = map_widget->mapToViewport(MapCoordF(20, 0)).toPoint();
	auto hover = [&]() {
		QMouseEvent move(QEvent::MouseMove, end_point, map_widget->mapToGlobal(end_point), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(map_widget, &move);
		QApplication::processEvents();
	};
	auto space_click = [&]() {
		hover();
		QTest::keyPress(map_widget, Qt::Key_Space);
		QTest::mouseClick(map_widget, Qt::LeftButton, {}, end_point);
		QTest::keyRelease(map_widget, Qt::Key_Space);
		QApplication::processEvents();
	};
	auto const index = line->getCoordinateCount() - 1;
	
	space_click();
	auto c = line->getCoordinate(index);
	QVERIFY(c.isDashPoint());
	QVERIFY(c.flags() & MapCoord::OcdCornerPoint);
	QVERIFY(!(c.flags() & MapCoord::OcdDashPoint));
	
	space_click();
	c = line->getCoordinate(index);
	QVERIFY(c.isDashPoint());
	QVERIFY(c.flags() & MapCoord::OcdDashPoint);
	QVERIFY(!(c.flags() & MapCoord::OcdCornerPoint));
	
	space_click();
	c = line->getCoordinate(index);
	QVERIFY(!c.isDashPoint());
	QVERIFY(!(c.flags() & (MapCoord::OcdDashPoint | MapCoord::OcdCornerPoint)));
	
	editor->setTool(nullptr);
	window->deleteLater();
	QApplication::processEvents();
}

QTEST_MAIN(DistanceCheckTest)
