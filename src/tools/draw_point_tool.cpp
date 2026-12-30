/*
 *    Copyright 2012-2014 Thomas Schöps
 *    Copyright 2013-2019 Kai Pastor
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


#include "draw_point_tool.h"

#include <algorithm>
#include <cmath>

#include <Qt>
#include <QtGlobal>
#include <QtMath>
#include <QCursor>
#include <QFlags>
#include <QKeyEvent>
#include <QLatin1Char>
#include <QLatin1String>
#include <QLocale>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QRgb>
#include <QString>
#include <QStringList>
#include <QToolTip>
#include <QVBoxLayout>
#include <QPushButton>
#include <QPainterPathStroker>
#include <QPainterPath>
#include <QLabel>
#include <QHBoxLayout>
#include <QFrame>

#include "settings.h"
#include "core/map.h"
#include "core/map_part.h"
#include "core/map_coord.h"
#include "core/map_view.h"
#include "core/objects/object.h"
#include "core/renderables/renderable.h"
#include "core/symbols/symbol.h"
#include "core/symbols/point_symbol.h"
#include "gui/main_window.h"
#include "gui/modifier_key.h"
#include "gui/widgets/key_button_bar.h"
#include "gui/map/map_editor.h"
#include "gui/map/map_widget.h"
#include "tools/distance_check.h"
#include "tools/tool.h"
#include "tools/tool_base.h"
#include "tools/tool_helpers.h"
#include "undo/object_undo.h"
#include "util/util.h"


namespace OpenOrienteering {

DrawPointTool::DrawPointTool(MapEditorController* editor, QAction* tool_action)
: MapEditorToolBase(QCursor(QPixmap(QString::fromLatin1(":/images/cursor-draw-point.png")), 11, 11), DrawPoint, editor, tool_action)
, renderables(new MapRenderables(map()))
{
	// all done in initImpl()
}

DrawPointTool::~DrawPointTool()
{
	if (proposal_widget)
		proposal_widget->deleteLater();
	if (preview_object)
		renderables->removeRenderablesOfObject(preview_object.get(), false);
}

void DrawPointTool::initImpl()
{
	if (editor->isInMobileMode())
	{
		// Create key replacement bar
		key_button_bar = new KeyButtonBar(editor->getMainWidget());
		key_button_bar->addModifierButton(Qt::ShiftModifier, tr("Snap", "Snap to existing objects"));
		key_button_bar->addModifierButton(Qt::ControlModifier, tr("Angle", "Using constrained angles"));
		key_button_bar->addKeyButton(Qt::Key_Escape, tr("Reset", "Reset rotation"));
		editor->showPopupWidget(key_button_bar, QString{});
	}
	
	if (!preview_object)
	{
		if (editor->activeSymbol()->getType() == Symbol::Point)
			preview_object.reset(new PointObject(editor->activeSymbol()->asPoint()));
		else
			preview_object.reset(new PointObject(Map::getUndefinedPoint()));
	}
	
	distance_rules = DistanceRules::fromSettings();
	
	angle_helper->addDefaultAnglesDeg(0);
	angle_helper->setActive(false);
	
	snap_helper->setFilter(SnappingToolHelper::NoSnapping);
	
	connect(editor, &MapEditorController::activeSymbolChanged, this, &DrawPointTool::activeSymbolChanged);
	connect(map(), &Map::symbolDeleted, this, &DrawPointTool::symbolDeleted);
}

void DrawPointTool::activeSymbolChanged(const Symbol* symbol)
{
	if (!symbol)
		switchToDefaultDrawTool(nullptr);
	else if (symbol->isHidden())
		deactivate();
	else if (symbol->getType() != Symbol::Point)
		switchToDefaultDrawTool(symbol);
	else if (preview_object)
	{
		renderables->removeRenderablesOfObject(preview_object.get(), false);
		preview_object->setRotation(0);
		preview_object->setSymbol(symbol, true);
		// Let update happen on later event.
	}
}

void DrawPointTool::symbolDeleted(int /*unused*/, const Symbol* symbol)
{
	if (preview_object && preview_object->getSymbol() == symbol)
		deactivate();
}

void DrawPointTool::updatePreviewObject(const MapCoordF& pos)
{
	renderables->removeRenderablesOfObject(preview_object.get(), false);
	preview_object->setPosition(pos);
	preview_object->update();
	renderables->insertRenderablesOfObject(preview_object.get());
	updateZones(pos);
	updateDirtyRect();
}

void DrawPointTool::createObject()
{
	// A proposal still open when the next point is placed: keep the point where it is.
	resolveProposal(false);
	
	PointObject* point = preview_object->duplicate()->asPoint();
	
	// Distance check (ISOM 2017-2). Alt skips the check for one click.
	MapCoordF new_position;
	QString message;
	auto proposed = false;
	auto const mode = Settings::getInstance().getSetting(Settings::DistanceCheck_Mode).toInt();
	if (mode != Settings::DistanceCheck_Off && !(active_modifiers & Qt::AltModifier))
		proposed = checkDistances(*point, mode != Settings::DistanceCheck_Warn, new_position, message);
	
	int index = map()->addObject(point);
	map()->clearObjectSelection(false);
	map()->addObjectToSelection(point, true);
	map()->setObjectsDirty();
	
	auto undo_step = new DeleteObjectsUndoStep(map());
	undo_step->addObject(index);
	map()->push(undo_step);
	
	if (proposed && mode == Settings::DistanceCheck_MoveDirectly)
	{
		movePoint(point, new_position);
		message += QLatin1Char('\n') + tr("Ctrl+Z: lägg punkten där du klickade. Ctrl+Z igen: ta bort den.");
	}
	else if (proposed)
	{
		pending_object = point;
		pending_position = new_position;
		showProposal(message);
		updateDirtyRect();
		return;
	}
	
	if (!message.isEmpty())
	{
		mainWindow()->showStatusBarMessage(QString(message).replace(QLatin1Char('\n'), QLatin1String(" | ")), 12000);
		if (!editor->isInMobileMode() && cur_map_widget)
			QToolTip::showText(cur_map_widget->mapToGlobal(cur_pos), message, cur_map_widget);
	}
}

bool DrawPointTool::checkDistances(const PointObject& point, bool may_move, MapCoordF& result, QString& message)
{
	QString error;
	distance_rules = DistanceRules::fromSettings(&error);
	if (distance_rules.isEmpty())
		return false;
	DistanceChecker const checker(*map(), distance_rules);
	auto const position = point.getCoordF();
	auto violations = checker.check(point, position);
	if (violations.empty())
	{
		message = error;
		return false;
	}
	
	QLocale const locale(QLocale::Swedish, QLocale::Sweden);
	auto const asks_to_move = std::any_of(violations.begin(), violations.end(), [](auto const& v) { return v.asksToMove(); });
	if (may_move && asks_to_move)
	{
		auto const max_move = Settings::getInstance().getSetting(Settings::DistanceCheck_MaxMoveMM).toDouble();
		MapCoordF new_position;
		if (checker.findPosition(point, position, max_move, new_position))
		{
			auto const moved_mm = std::sqrt(position.distanceSquaredTo(new_position)) / checker.scaleFactor();
			auto const metres = moved_mm * 15.0;  // ISOM mm at 1:15 000
			result = new_position;
			message = DistanceChecker::describe(violations)
			          + QLatin1Char('\n') + tr("Ny plats: %1 mm (%2 m) bort.")
			          .arg(locale.toString(moved_mm, 'f', 2), locale.toString(metres, 'f', 1));
			auto const remaining = checker.check(point, new_position);
			if (!remaining.empty())
				message += QLatin1Char('\n') + tr("Kvar på nya platsen:") + QLatin1Char('\n') + DistanceChecker::describe(remaining);
			return true;
		}
		message = tr("Ingen giltig plats inom %1 mm. Punkten ligger där du klickade:")
		          .arg(locale.toString(max_move, 'f', 2))
		          + QLatin1Char('\n') + DistanceChecker::describe(violations);
		return false;
	}
	
	message = tr("Avståndsvarning:") + QLatin1Char('\n') + DistanceChecker::describe(violations);
	return false;
}

void DrawPointTool::movePoint(PointObject* point, const MapCoordF& position)
{
	// The move is an undo step of its own:
	// Ctrl+Z puts the point back where the user clicked.
	auto move_undo_step = new ReplaceObjectsUndoStep(map());
	auto undo_duplicate = point->duplicate();
	undo_duplicate->setMap(map());
	move_undo_step->addObject(point, undo_duplicate);
	map()->push(move_undo_step);
	
	point->setPosition(position);
	point->update();
	map()->setObjectsDirty();
	map()->emitSelectionEdited();
}

void DrawPointTool::showProposal(const QString& text)
{
	if (proposal_widget)
		proposal_widget->deleteLater();
	auto* widget = cur_map_widget ? cur_map_widget : editor->getMainWidget();
	if (!widget)
		return;
	
	auto const mobile = editor->isInMobileMode();
	auto* frame = new QFrame(widget);
	frame->setAutoFillBackground(true);
	frame->setFrameShape(QFrame::StyledPanel);
	frame->setStyleSheet(QStringLiteral("QFrame { background: #1f2937; color: white; border-radius: 10px; }"
	                                    "QLabel { color: white; }"
	                                    "QPushButton { min-height: %1px; padding: 0 14px; border-radius: 8px; font-weight: bold; }"
	                                    "QPushButton#move { background: #3b82f6; color: white; }"
	                                    "QPushButton#keep { background: #374151; color: #e5e7eb; }")
	                     .arg(mobile ? 48 : 30));
	auto* layout = new QVBoxLayout(frame);
	auto* label = new QLabel(text);
	label->setWordWrap(true);
	label->setMaximumWidth(mobile ? 340 : 420);
	layout->addWidget(label);
	auto* buttons = new QHBoxLayout();
	auto* keep = new QPushButton(tr("Behåll här"));
	keep->setObjectName(QStringLiteral("keep"));
	auto* move = new QPushButton(tr("Flytta"));
	move->setObjectName(QStringLiteral("move"));
	move->setDefault(true);
	buttons->addStretch(1);
	buttons->addWidget(keep);
	buttons->addWidget(move);
	layout->addLayout(buttons);
	if (!mobile)
		layout->addWidget(new QLabel(tr("Enter: flytta · Esc: behåll")));
	connect(move, &QPushButton::clicked, this, [this]() { resolveProposal(true); });
	connect(keep, &QPushButton::clicked, this, [this]() { resolveProposal(false); });
	
	// Place it near the proposed position, inside the map widget.
	frame->adjustSize();
	auto pos = widget->mapToViewport(pending_position).toPoint() + QPoint(-frame->width() / 2, 24);
	pos.setX(qBound(4, pos.x(), std::max(4, widget->width() - frame->width() - 4)));
	if (pos.y() + frame->height() > widget->height() - 4)
		pos.setY(widget->mapToViewport(pending_position).toPoint().y() - frame->height() - 24);
	pos.setY(qBound(4, pos.y(), std::max(4, widget->height() - frame->height() - 4)));
	frame->move(pos);
	frame->show();
	frame->raise();
	proposal_widget = frame;
}

void DrawPointTool::resolveProposal(bool accept)
{
	if (proposal_widget)
	{
		proposal_widget->hide();
		proposal_widget->deleteLater();
		proposal_widget = nullptr;
	}
	if (!pending_object)
		return;
	auto* point = pending_object;
	pending_object = nullptr;
	// The point may have been removed meanwhile (e.g. by undo).
	if (accept && map()->getCurrentPart() && map()->getCurrentPart()->contains(point))
		movePoint(point, pending_position);
	updateDirtyRect();
}

void DrawPointTool::updateZones(const MapCoordF& pos)
{
	zones.clear();
	auto const mode = Settings::getInstance().getSetting(Settings::DistanceCheck_Mode).toInt();
	if (mode == Settings::DistanceCheck_Off
	    || !Settings::getInstance().getSetting(Settings::DistanceCheck_ShowZones).toBool()
	    || distance_rules.isEmpty()
	    || !preview_object || preview_object->getSymbol()->getType() != Symbol::Point)
		return;
	DistanceChecker const checker(*map(), distance_rules);
	zones_centre = pos;
	zones_radius = 3.0 * checker.scaleFactor();  // 3 mm on a 1:15 000 map (45 m)
	zones = checker.zones(*preview_object, pos, zones_radius);
}

void DrawPointTool::drawDistanceCheck(QPainter* painter, MapWidget* widget)
{
	auto const* map_view = widget->getMapView();
	auto const px_per_mm = map_view->lengthToPixel(1000.0);
	painter->save();
	painter->setRenderHint(QPainter::Antialiasing);
	
	if (!zones.empty() && !isDragging())
	{
		// The zones near the cursor only, faded at the edge.
		auto const centre = widget->mapToViewport(zones_centre);
		auto const radius_px = zones_radius * px_per_mm;
		QPainterPath clip;
		clip.addEllipse(centre, radius_px, radius_px);
		painter->setClipPath(clip);
		
		QPainterPath required, recommended;
		required.setFillRule(Qt::WindingFill);
		recommended.setFillRule(Qt::WindingFill);
		for (auto const& zone : zones)
		{
			auto& target = zone.required ? required : recommended;
			auto const d = zone.distance * px_per_mm;
			if (zone.other->getType() == Object::Point)
			{
				target.addEllipse(widget->mapToViewport(zone.other->asPoint()->getCoordF()), d, d);
			}
			else if (zone.other->getType() == Object::Path)
			{
				QPainterPath line;
				for (auto const& part : zone.other->asPath()->parts())
				{
					auto first = true;
					for (auto const& pc : part.path_coords)
					{
						auto const p = widget->mapToViewport(pc.pos);
						if (first)
							line.moveTo(p);
						else
							line.lineTo(p);
						first = false;
					}
					if (part.isClosed())
						line.closeSubpath();
				}
				QPainterPathStroker stroker;
				stroker.setWidth(2 * d);
				stroker.setCapStyle(Qt::RoundCap);
				stroker.setJoinStyle(Qt::RoundJoin);
				target.addPath(stroker.createStroke(line));
			}
		}
		painter->setPen(Qt::NoPen);
		painter->fillPath(recommended, QColor(245, 158, 11, 60));
		painter->fillPath(required, QColor(234, 88, 12, 90));
		painter->setClipping(false);
	}
	
	if (pending_object)
	{
		// The proposal: a line from the point to the new position, and a ring there.
		auto const from = widget->mapToViewport(pending_object->getCoordF());
		auto const to = widget->mapToViewport(pending_position);
		auto const& extent = pending_object->getExtent();
		auto const ring = std::max(8.0, 0.5 * std::max(extent.width(), extent.height()) * px_per_mm + 4);
		QPen pen(QColor(59, 130, 246), 2, Qt::DashLine);
		painter->setPen(pen);
		painter->setBrush(Qt::NoBrush);
		painter->drawLine(from, to);
		pen.setStyle(Qt::SolidLine);
		pen.setWidth(3);
		painter->setPen(pen);
		painter->drawEllipse(to, ring, ring);
	}
	
	painter->restore();
}

void DrawPointTool::leaveEvent(QEvent* /*unused*/)
{
	zones.clear();
	map()->clearDrawingBoundingBox();
}

void DrawPointTool::mouseMove()
{
	Q_ASSERT(!editingInProgress());
	updatePreviewObject(constrained_pos_map);
}

void DrawPointTool::clickPress()
{
	updatePreviewObject(constrained_pos_map);
}

void DrawPointTool::clickRelease()
{
	createObject();
	
	map()->clearDrawingBoundingBox();
	renderables->removeRenderablesOfObject(preview_object.get(), false);
	if (pending_object)
		updateDirtyRect();  // keep showing the proposal
	updateStatusText();
}

void DrawPointTool::dragStart()
{
	setEditingInProgress(true);
}

void DrawPointTool::dragMove()
{
	if (preview_object->getSymbol()->isRotatable())
	{
		bool enable_angle_helper = active_modifiers & Qt::ControlModifier;
		if (angle_helper->isActive() != enable_angle_helper)
		{
			angle_helper->setActive(enable_angle_helper, preview_object->getCoordF());
			updateConstrainedPositions();
		}
		
		renderables->removeRenderablesOfObject(preview_object.get(), false);
		preview_object->setRotation(calculateRotation(constrained_pos, constrained_pos_map));
		preview_object->update();
		renderables->insertRenderablesOfObject(preview_object.get());
		updateDirtyRect();
		
		updateStatusText();
	}
}

void DrawPointTool::dragFinish()
{
	setEditingInProgress(false);
	clickRelease();
	angle_helper->setActive(false);
}

bool DrawPointTool::keyPress(QKeyEvent* event)
{
	if (pending_object)
	{
		switch (event->key())
		{
		case Qt::Key_Return:
		case Qt::Key_Enter:
			resolveProposal(true);
			return true;
		case Qt::Key_Escape:
			resolveProposal(false);
			return true;
		default:
			break;
		}
	}
	
	switch (event->key())
	{
	case Qt::Key_Tab:
		deactivate();
		return true;
	
	case Qt::Key_Escape:
	case Qt::Key_0:
		if (!editingInProgress())
		{
			preview_object->setRotation(0);
			updateStatusText();
			if (!editor->isInMobileMode())
				mouseMove();
			return true;
		}
		break;
		
	case Qt::Key_Control:
		if (isDragging())
			dragMove();
		return false; // not consuming Ctrl
		
	case Qt::Key_Shift:
		snap_helper->setFilter(SnappingToolHelper::AllTypes);
		reapplyConstraintHelpers();
		return false; // not consuming Shift
		
	}
	return false;
}

bool DrawPointTool::keyRelease(QKeyEvent* event)
{
	switch (event->key())
	{
	case Qt::Key_Control:
		if (isDragging())
			dragMove();
		return false; // not consuming Ctrl
		
	case Qt::Key_Shift:
		snap_helper->setFilter(SnappingToolHelper::NoSnapping);
		reapplyConstraintHelpers();
		return false; // not consuming Shift
		
	}
	
	return false;
}

void DrawPointTool::drawImpl(QPainter* painter, MapWidget* widget)
{
	Q_ASSERT(preview_object);
	
	drawDistanceCheck(painter, widget);
	
	const MapView* map_view = widget->getMapView();
	painter->save();
	painter->translate(widget->width() / 2.0 + map_view->panOffset().x(),
	                   widget->height() / 2.0 + map_view->panOffset().y());
	painter->setWorldTransform(map_view->worldTransform(), true);
	
	RenderConfig config = { *map(), map_view->calculateViewedRect(widget->viewportToView(widget->rect())), map_view->calculateFinalZoomFactor(), RenderConfig::Tool, 0.5 };
	renderables->draw(painter, config);
	
	painter->restore();
	
	if (preview_object->getSymbol()->isRotatable())
	{
		if (isDragging())
		{
			painter->setRenderHint(QPainter::Antialiasing);
			
			QPen pen(qRgb(255, 255, 255));
			pen.setWidth(3);
			painter->setPen(pen);
			painter->drawLine(widget->mapToViewport(preview_object->getCoordF()), widget->mapToViewport(constrained_pos_map));
			painter->setPen(active_color);
			painter->drawLine(widget->mapToViewport(preview_object->getCoordF()), widget->mapToViewport(constrained_pos_map));
			
			angle_helper->draw(painter, widget);
		}
		
		if (active_modifiers & Qt::ShiftModifier)
		{
			snap_helper->draw(painter, widget);
		}
	}
}

int DrawPointTool::updateDirtyRectImpl(QRectF& rect)
{
	Q_ASSERT(preview_object);
	
	int result = 0;
	rectIncludeSafe(rect, preview_object->getExtent());
	if (!zones.empty())
	{
		rectIncludeSafe(rect, QRectF(zones_centre.x() - zones_radius, zones_centre.y() - zones_radius,
		                             2 * zones_radius, 2 * zones_radius));
	}
	if (pending_object)
	{
		rectIncludeSafe(rect, pending_object->getExtent());
		rectInclude(rect, pending_position);
		result = std::max(result, 40);
	}
	if (isDragging() && preview_object->getSymbol()->isRotatable())
	{
		rectInclude(rect, constrained_click_pos_map);
		rectInclude(rect, constrained_pos_map);
		result = qMax(3, angle_helper->getDisplayRadius());
	}
	
	return result;
}

double DrawPointTool::calculateRotation(const QPointF& mouse_pos, const MapCoordF& mouse_pos_map) const
{
	double result = 0.0;
	if (isDragging())
	{
		QPoint preview_object_pos = cur_map_widget->mapToViewport(preview_object->getCoordF()).toPoint();
		if ((mouse_pos - preview_object_pos).manhattanLength() >= startDragDistance())
			result = -atan2(mouse_pos_map.x() - preview_object->getCoordF().x(), preview_object->getCoordF().y() - mouse_pos_map.y());
	}
	return result;
}

void DrawPointTool::updateStatusText()
{
	if (isDragging())
	{
		auto angle = qRadiansToDegrees(preview_object->getRotation());
		setStatusBarText( tr("<b>Angle:</b> %1° ").arg(QLocale().toString(angle, 'f', 1)) + QLatin1String("| ") +
		                  tr("<b>%1</b>: Fixed angles. ").arg(ModifierKey::control()) );
	}
	else if (preview_object->getSymbol()->isRotatable())
	{
		auto parts = QStringList {
		    tr("<b>Click</b>: Create a point object."),
		    tr("<b>Drag</b>: Create an object and set its orientation."),
		};
		auto angle = qRadiansToDegrees(preview_object->getRotation());
		if (!qIsNull(angle))
		{
			parts.push_front(tr("<b>Angle:</b> %1° ").arg(QLocale().toString(angle, 'f', 1)) + QLatin1Char('|'));
			parts.push_back(tr("<b>%1, 0</b>: Reset rotation.").arg(ModifierKey::escape()));
		}
		setStatusBarText(parts.join(QLatin1Char(' ')));
	}
	else
	{
		// Same as click_text above.
		setStatusBarText(tr("<b>Click</b>: Create a point object."));
	}
}

void DrawPointTool::objectSelectionChangedImpl()
{
	// nothing
}


}  // namespace OpenOrienteering
