#ifndef DISTANCE_CHECK_T_H
#define DISTANCE_CHECK_T_H
#include <QObject>
class DistanceCheckTest : public QObject
{
	Q_OBJECT
public:
	explicit DistanceCheckTest(QObject* parent = nullptr);
private slots:
	void initTestCase();
	void builtinRules();
	void csvWithTitleRowsAndCommas();
	void stoneNearCliffWarns();
	void stoneNearContourIsAllowed();
	void stonesOnTopOfEachOtherAreMoved();
	void brokenGroundDotsAreMovedApart();
	void depressionMustNotTouchContour();
	void sameRulesForContourAndFormLine();
	void patternDotsDoNotWarnAgainstOtherColours();
	void notInsideAreas();
	void shapeIsMeasuredNotCentre();
	void zonesAroundObjects();
	void enlargedMapScalesDistances();
	void proposalInEditor();
	void pointTypesWithSpaceClick();
	void isomPairMatrix();
};
#endif
