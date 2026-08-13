#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <QSqlDatabase>
#include <vector>
#include <QString>

struct CameraConfig {
    int id;
    QString name;
    QString inputUrl;
    QString outputUrl;
    QString overlayText;
    bool isActive;
};


class DatabaseManager
{
public:
    DatabaseManager() = delete;
    static bool initDatabase(const QString &db_Path);
    static QSqlDatabase getDatabase();
    static std::vector<CameraConfig> getActiveCameras();
};

#endif // DATABASEMANAGER_H
