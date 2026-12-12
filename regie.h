#pragma once
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTime>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class QMediaPlayer;
class QAudioOutput;
class QVideoSink;

// Cœur de la régie : état de la séance, scène en cours, timer ET lecteur vidéo.
// Les Widgets l'appellent, le QML le lit (context property "regie").
// MainWindow ne touche jamais au QMediaPlayer : tout passe par les fonctions ci-dessous.
class Regie : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString scene READ scene NOTIFY sceneChanged)
    Q_PROPERTY(QString titre READ titre NOTIFY seanceChanged)
    Q_PROPERTY(QString duree READ duree NOTIFY seanceChanged)
    Q_PROPERTY(QString langue READ langue NOTIFY seanceChanged)
    Q_PROPERTY(QString heureDebut READ heureDebut NOTIFY seanceChanged)
    Q_PROPERTY(QString messageInfos READ messageInfos NOTIFY seanceChanged)
    Q_PROPERTY(QUrl affiche READ affiche NOTIFY seanceChanged)
    Q_PROPERTY(QUrl logo READ logo NOTIFY seanceChanged)
    Q_PROPERTY(QVariantList snacks READ snacks NOTIFY seanceChanged)
    Q_PROPERTY(QString compteARebours READ compteARebours NOTIFY compteChanged)
    Q_PROPERTY(double timerProgression READ timerProgression NOTIFY compteChanged)
    Q_PROPERTY(bool timerActif READ timerActif NOTIFY timerChanged)
    Q_PROPERTY(QString texteSousTitreExterne READ texteSousTitreExterne NOTIFY texteSousTitreExterneChanged)

public:
    explicit Regie(QObject *parent = nullptr);

    // --- lecture des propriétés ---
    QString scene() const { return m_scene; }
    QString titre() const { return m_titre; }
    QString duree() const { return m_duree; }
    QString langue() const { return m_langue; }
    QString heureDebut() const { return m_debut.toString("HH:mm"); }
    QString messageInfos() const { return m_message; }
    QUrl affiche() const { return m_affiche; }
    QUrl logo() const { return m_logo; }
    QVariantList snacks() const { return m_snacks; }
    QString compteARebours() const { return m_compte; }
    double timerProgression() const;
    bool timerActif() const { return m_actif; }
    int timerDuree() const { return m_timerDuree; }
    QTime debut() const { return m_debut; }

    // --- séance ---
    void definirSeance(const QString &titre, const QString &duree, const QString &langue,
                       const QTime &debut, const QString &message);
    void definirSnacks(const QVariantList &snacks);
    void definirAffiche(const QUrl &url);
    void definirLogo(const QUrl &url);

    // --- timer ---
    void definirTimer(int secondes);          // durée configurée (remet le timer à cette valeur s'il est arrêté)
    void setAutoFilm(bool oui) { m_autoFilm = oui; }
    bool autoFilm() const { return m_autoFilm; }

    // --- film / lecteur ---
    void chargerFilm(const QUrl &url);        // url vide ou fichier absent -> aucun film chargé
    bool chargerSousTitres(const QUrl &url);  // fichier externe .srt / .vtt
    bool filmCharge() const { return m_filmCharge; }
    qint64 position() const;
    qint64 dureeFilm() const;
    bool enLecture() const;
    QStringList pistesAudio() const;
    int pisteAudioActive() const;
    QStringList pistesSousTitres() const;
    int pisteSousTitresActive() const;
    QString texteSousTitreExterne() const { return m_sousTitresExternesActifs ? m_texteSousTitreExterne : QString(); }

    // Appelé par display.qml pour brancher son VideoOutput au lecteur
    Q_INVOKABLE void attacherSortieVideo(QObject *sortie);

public slots:
    void setScene(const QString &scene);      // attente, timer, film, fin
    Q_INVOKABLE void sceneSuivante();         // aussi appelable depuis le QML
    Q_INVOKABLE void scenePrecedente();

    void lancerTimer();
    void pauseTimer();
    void basculerTimer();                     // lancer <-> pause
    void reinitialiserTimer();

    void basculerLecture();                   // lecture <-> pause
    void sauter(int secondes);                // relatif : -10, +10...
    void setPosition(qint64 ms);
    void setVolume(int pourcent);             // 0..100 (le curseur est perceptuel, converti en linéaire)
    void setPisteAudio(int index);
    void setPisteSousTitres(int index);       // -1 = aucun

signals:
    void sceneChanged();
    void seanceChanged();
    void compteChanged();
    void timerChanged();                      // actif / arrêté
    void timerTermine();
    void texteSousTitreExterneChanged();

    void positionChanged(qint64 ms);
    void dureeFilmChanged(qint64 ms);
    void pistesChanged();
    void lectureChanged(bool enLecture);
    void erreur(const QString &message);      // à afficher dans la barre d'état

private:
    struct SousTitreCue {
        qint64 debutMs = 0;
        qint64 finMs = 0;
        QString texte;
    };

    void tick();
    void majTexte();
    void majSousTitreExterne(qint64 ms);

    QString m_scene;   // vide au départ : la 1re scène émet bien le signal
    QString m_titre, m_duree, m_langue, m_message;
    QTime m_debut = QTime(20, 0);
    QUrl m_affiche, m_logo;
    QVariantList m_snacks;

    // timer
    int m_timerDuree = 600;           // secondes
    qint64 m_restantMs = 600000;
    qint64 m_baseMs = 0;
    bool m_actif = false;
    bool m_autoFilm = true;
    QString m_compte = "10:00";
    QElapsedTimer m_chrono;
    QTimer m_tick;

    // lecteur
    bool m_filmCharge = false;
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audio = nullptr;
    QPointer<QVideoSink> m_videoSink;

    // sous-titres externes
    QList<SousTitreCue> m_sousTitresExternes;
    QString m_nomSousTitresExternes;
    bool m_sousTitresExternesActifs = false;
    QString m_texteSousTitreExterne;
};
