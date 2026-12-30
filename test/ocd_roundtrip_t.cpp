#include "ocd_roundtrip_t.h"

#include <memory>
#include <QtTest>
#include <QBuffer>

#include "global.h"
#include "core/map.h"
#include "core/map_color.h"
#include "core/map_coord.h"
#include "core/objects/object.h"
#include "core/symbols/area_symbol.h"
#include "core/symbols/line_symbol.h"
#include "fileformats/file_format.h"
#include "fileformats/file_import_export.h"
#include "fileformats/ocd_file_format.h"

using namespace OpenOrienteering;

OcdRoundtripTest::OcdRoundtripTest(QObject* parent) : QObject(parent) {}

void OcdRoundtripTest::initTestCase()
{
	doStaticInitializations();
}

void OcdRoundtripTest::roundtrip_data()
{
	QTest::addColumn<int>("version");
	for (int v : {8, 9, 10, 11, 12})
		QTest::newRow(QByteArray::number(v)) << v;
}

namespace {
using F = MapCoord;
MapCoord c(double x, double y, int flags) { return MapCoord(x, y, MapCoord::Flags(flags)); }

std::unique_ptr<Map> saveAndLoad(const Map& input, const FileFormat& format)
{
	auto out = std::make_unique<Map>();
	auto exporter = format.makeExporter({}, &input, nullptr);
	auto importer = format.makeImporter({}, out.get(), nullptr);
	QBuffer buffer;
	exporter->setDevice(&buffer);
	importer->setDevice(&buffer);
	if (buffer.open(QIODevice::ReadWrite) && exporter->doExport() && buffer.seek(0) && importer->doImport())
		return out;
	return {};
}
}

void OcdRoundtripTest::roundtrip()
{
	QFETCH(int, version);
	Map map;
	map.setScaleDenominator(10000);
	auto* color = new MapColor(QStringLiteral("black"), 0);
	map.addColor(color, 0);
	auto* line = new LineSymbol();
	line->setColor(color);
	line->setLineWidth(0.5);
	line->setNumberComponent(0, 101);
	map.addSymbol(line, 0);
	auto* area = new AreaSymbol();
	area->setColor(color);
	area->setNumberComponent(0, 102);
	map.addSymbol(area, 1);
	
	const int K = F::OcdKnown;
	// Öppen linje med alla OCAD-flaggor (som efter import)
	MapCoordVector open_line = {
	    c(0, 0,   K | F::OcdCornerPoint | F::DashPoint),
	    c(10, 0,  K | F::OcdNoLeftLine),
	    c(20, 0,  K | F::OcdDashPoint | F::DashPoint | F::OcdVirtualLine),
	    c(30, 5,  K | F::OcdCornerPoint | F::OcdDashPoint | F::DashPoint),
	    c(40, 5,  K | F::OcdNoRightLine),
	};
	// Sluten linje: startpunkten är hörnpunkt, slutpunkten inte
	MapCoordVector closed_line = {
	    c(0, 50,  K | F::OcdCornerPoint | F::DashPoint),
	    c(10, 50, K),
	    c(10, 60, K | F::OcdNoLeftLine),
	    c(0, 50,  K | F::DashPoint | F::ClosePoint),
	};
	// Yta där OOM lagt till en slutpunkt vid import
	MapCoordVector area_coords = {
	    c(100, 0,   K | F::OcdCornerPoint | F::DashPoint),
	    c(110, 0,   K | F::OcdVirtualLine),
	    c(110, 10,  K),
	    c(100, 10,  K),
	    c(100, 0,   K | F::OcdCornerPoint | F::DashPoint | F::ClosePoint | F::OcdImplicitClose),
	};
	std::vector<MapCoordVector> all = { open_line, closed_line, area_coords };
	map.addObject(new PathObject(line, open_line));
	map.addObject(new PathObject(line, closed_line));
	map.addObject(new PathObject(area, area_coords));
	
	OcdFileFormat format{quint16(version)};
	auto out = saveAndLoad(map, format);
	QVERIFY(out);
	auto* part = out->getPart(0);
	QCOMPARE(part->getNumObjects(), 3);
	// OCD8 har ingen plats för vissa flaggor? Vi jämför ändå allt.
	for (int i = 0; i < 3; ++i)
	{
		auto const& got = part->getObject(i)->getRawCoordinateVector();
		auto const& want = all[std::size_t(i)];
		if (got.size() != want.size()) { for (auto& g : got) qWarning("obj %d type %d: %g %g flags %d", i, int(part->getObject(i)->getSymbol()->getType()), g.x(), g.y(), int(g.flags())); }
		QCOMPARE(got.size(), want.size());
		for (std::size_t j = 0; j < got.size(); ++j)
		{
			if (got[j].flags() != want[j].flags())
				qWarning("objekt %d punkt %d: fick %d, väntade %d", i, int(j), int(got[j].flags()), int(want[j].flags()));
			QCOMPARE(int(got[j].flags()), int(want[j].flags()));
			QVERIFY(got[j].isPositionEqualTo(want[j]));
		}
	}
}

/*
 * We select a non-standard QPA because we don't need a real GUI window.
 */
#ifndef Q_OS_MACOS
namespace  {
	auto const Q_DECL_UNUSED qpa_selected = qputenv("QT_QPA_PLATFORM", "offscreen");  // clazy:exclude=non-pod-global-static
}
#endif

QTEST_MAIN(OcdRoundtripTest)
