#include "databasemanager.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

bool DatabaseManager::initDatabase(const QString &db_Path) {
    if (QSqlDatabase::contains("Cameras")) {
        QSqlDatabase db = QSqlDatabase::database("Cameras");
        if (db.isOpen()) {
            return true;
        }
    }

    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "Cameras");
    db.setDatabaseName(db_Path);

    if (!db.open()) {
        qDebug() << "Database error: " << db.lastError().text();
        return false;
    } else {
        qDebug() << "Database opened successfully";
    }

    return true;
}

QSqlDatabase DatabaseManager::getDatabase() {
    return QSqlDatabase::database("Cameras");
}

std::vector<CameraConfig> DatabaseManager::getActiveCameras() {
    std::vector<CameraConfig> cameras;

    QSqlDatabase db = getDatabase();
    if (!db.isOpen()) {
        qDebug() << "Cannot execute query: Database is not open!";
        return cameras;
    }

    QSqlQuery camQuery(db);
    camQuery.setForwardOnly(true);
    QString query = "SELECT id, name, input_url, output_url, overlay_text, is_active FROM cameras WHERE is_active = 1";

    if (!camQuery.exec(query)) {
        qDebug() << "Query execution error: " << camQuery.lastError().text();
        return cameras;
    }

    while (camQuery.next()) {
        CameraConfig cfg;
        cfg.id = camQuery.value("id").toInt();
        cfg.name = camQuery.value("name").toString();
        cfg.inputUrl = camQuery.value("input_url").toString();
        cfg.outputUrl = camQuery.value("output_url").toString();
        cfg.overlayText = camQuery.value("overlay_text").toString();
        cfg.isActive = camQuery.value("is_active").toBool();

        cameras.push_back(std::move(cfg));
    }
    qDebug() << "Loaded active cameras count:" << cameras.size();
    return cameras;
}
