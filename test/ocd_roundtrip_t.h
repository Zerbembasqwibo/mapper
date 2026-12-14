#ifndef OCD_ROUNDTRIP_T_H
#define OCD_ROUNDTRIP_T_H
#include <QObject>
class OcdRoundtripTest : public QObject
{
	Q_OBJECT
public:
	explicit OcdRoundtripTest(QObject* parent = nullptr);
private slots:
	void initTestCase();
	void roundtrip_data();
	void roundtrip();
};
#endif
