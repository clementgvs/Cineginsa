#include "regie.h"

#include <QAudio>
#include <QAudioOutput>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QVideoSink>
#include <QtMath>
#include <algorithm>

namespace {
    const QStringList kOrdre = {"attente", "timer", "film", "fin"};

    QString nomPiste(const QMediaMetaData &md, int i, const QString &defaut)
    {
        QStringList parts;
        const QVariant lang = md.value(QMediaMetaData::Language);
        if (lang.isValid()) {
            const auto l = lang.value<QLocale::Language>();
            if (l != QLocale::AnyLanguage && l != QLocale::C) {
                QString nom = QLocale(l).nativeLanguageName();
                if (!nom.isEmpty()) {
                    nom[0] = nom.at(0).toUpper();
                    parts << nom;
                }
            }
        }
        const QString titre = md.stringValue(QMediaMetaData::Title);
        if (!titre.isEmpty() && !parts.contains(titre, Qt::CaseInsensitive))
            parts << titre;

        return parts.isEmpty() ? QString("%1 %2").arg(defaut).arg(i + 1)
                               : QString("%1. %2").arg(i + 1).arg(parts.join(" – "));
    }

    QStringList nomsPistes(const QList<QMediaMetaData> &pistes, const QString &defaut)
    {
        QStringList noms;
        for (int i = 0; i < pistes.size(); ++i)
            noms << nomPiste(pistes.at(i), i, defaut);
        return noms;
    }

    QString nettoyerSousTitre(QString t)
    {
        t.remove(QRegularExpression(R"(\{[^}]*\})"));        // codes ASS : {i1} {\i1} {\an8} {\pos(..)}
        t.remove(QRegularExpression(R"(</?[^>]+>)"));        // balises <i> <b> <font ...>
        t.replace(QRegularExpression(R"(\\[Nn])"), "\n");    // \N = retour à la ligne
        t.replace("\\h", " ");
        return t.trimmed();
    }

    QString nettoyerSousTitreBrut(QString t)
    {
        t.remove(QRegularExpression(R"(\{[^}]*\})"));        // codes ASS : {i1} {\i1} {\an8} {\pos(..)}
        t.remove(QRegularExpression(R"(</?[^>]+>)"));        // balises <i> <b> <font ...>
        t.replace(QRegularExpression(R"(\\[Nn])"), "\n");    // \N = retour à la ligne
        t.replace("\\h", " ");
        return t.trimmed();
    }

    QString formaterSousTitreExterne(QString t)
    {
        // 1. Convertir les codes italiques/gras/soulignés ASS en balises temporaires
        t.replace(QRegularExpression(R"(\{\\i1\})"), "[[I_OPEN]]");
        t.replace(QRegularExpression(R"(\{\\i0?\})"), "[[I_CLOSE]]");
        t.replace(QRegularExpression(R"(\{\\b1\})"), "[[B_OPEN]]");
        t.replace(QRegularExpression(R"(\{\\b0?\})"), "[[B_CLOSE]]");
        t.replace(QRegularExpression(R"(\{\\u1\})"), "[[U_OPEN]]");
        t.replace(QRegularExpression(R"(\{\\u0?\})"), "[[U_CLOSE]]");

        // 2. Supprimer les autres codes ASS (ex: {\an8}, {\pos(...)})
        t.remove(QRegularExpression(R"(\{[^}]*\})"));

        // 3. Conserver les balises HTML simples (<i>, <b>, <u>) et supprimer les autres (<font>, <c.italic>, etc.)
        t.replace(QRegularExpression(R"(<\s*i\s*>)", QRegularExpression::CaseInsensitiveOption), "[[I_OPEN]]");
        t.replace(QRegularExpression(R"(<\s*/\s*i\s*>)", QRegularExpression::CaseInsensitiveOption), "[[I_CLOSE]]");
        t.replace(QRegularExpression(R"(<\s*b\s*>)", QRegularExpression::CaseInsensitiveOption), "[[B_OPEN]]");
        t.replace(QRegularExpression(R"(<\s*/\s*b\s*>)", QRegularExpression::CaseInsensitiveOption), "[[B_CLOSE]]");
        t.replace(QRegularExpression(R"(<\s*u\s*>)", QRegularExpression::CaseInsensitiveOption), "[[U_OPEN]]");
        t.replace(QRegularExpression(R"(<\s*/\s*u\s*>)", QRegularExpression::CaseInsensitiveOption), "[[U_CLOSE]]");
        t.remove(QRegularExpression(R"(</?[^>]+>)"));

        // 4. Échapper les caractères spéciaux HTML (&, <, >) du texte brut
        t = t.toHtmlEscaped();

        // 5. Restaurer les balises HTML valides et gérer les retours à la ligne
        t.replace("[[I_OPEN]]", "<i>");
        t.replace("[[I_CLOSE]]", "</i>");
        t.replace("[[B_OPEN]]", "<b>");
        t.replace("[[B_CLOSE]]", "</b>");
        t.replace("[[U_OPEN]]", "<u>");
        t.replace("[[U_CLOSE]]", "</u>");

        t.replace(QRegularExpression(R"(\\[Nn])"), "<br>");
        t.replace("\\h", " ");
        t.replace("\n", "<br>");

        return t.trimmed();
    }

}

Regie::Regie(QObject *parent) : QObject(parent)
{
    m_player = new QMediaPlayer(this);
    m_audio = new QAudioOutput(this);
    m_player->setAudioOutput(m_audio);
    setVolume(80);

    m_tick.setInterval(200);
    connect(&m_tick, &QTimer::timeout, this, &Regie::tick);
    majTexte();

    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 ms) {
        emit positionChanged(ms);
        majSousTitreExterne(ms);
    });
    connect(m_player, &QMediaPlayer::durationChanged, this, &Regie::dureeFilmChanged);
    connect(m_player, &QMediaPlayer::tracksChanged, this, [this] {
        if (m_sousTitresExternesActifs) {
            m_player->setActiveSubtitleTrack(-1);
            if (m_videoSink)
                m_videoSink->setSubtitleText(QString());
        }
        emit pistesChanged();
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState e) { emit lectureChanged(e == QMediaPlayer::PlayingState); });
    connect(m_player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &msg) { emit erreur("Erreur lecteur : " + msg); });
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus s) {
        if (s == QMediaPlayer::InvalidMedia) {
            m_filmCharge = false;
            emit erreur("Le film ne peut pas être lu (format ou fichier invalide).");
        }
    });
}

// scènes

void Regie::setScene(const QString &scene)
{
    if (scene == m_scene)
        return;

    if (scene == "film" && !m_filmCharge) {
        emit erreur("Impossible de lancer le film : aucun fichier valide n'est chargé (onglet Séance).");
        return;
    }

    const bool etaitFilm = (m_scene == "film");
    m_scene = scene;

    if (scene == "film") {
        m_player->play();
    } else if (etaitFilm) {
        m_player->pause();
    }
    emit sceneChanged();
}

void Regie::sceneSuivante()
{
    const int i = kOrdre.indexOf(m_scene);
    if (i < 0)
        setScene(kOrdre.first());
    else if (i < kOrdre.size() - 1)
        setScene(kOrdre.at(i + 1));
}

void Regie::scenePrecedente()
{
    const int i = kOrdre.indexOf(m_scene);
    if (i > 0)
        setScene(kOrdre.at(i - 1));
}

// séance

void Regie::definirSeance(const QString &titre, const QString &duree, const QString &langue,
                          const QTime &debut, const QString &message)
{
    m_titre = titre;
    m_duree = duree;
    m_langue = langue;
    m_debut = debut;
    m_message = message;
    emit seanceChanged();
}

void Regie::definirSnacks(const QVariantList &snacks)
{
    m_snacks = snacks;
    emit seanceChanged();
}

void Regie::definirAffiche(const QUrl &url)
{
    m_affiche = url;
    emit seanceChanged();
}

void Regie::definirLogo(const QUrl &url)
{
    m_logo = url;
    emit seanceChanged();
}

// film / lecteur

void Regie::chargerFilm(const QUrl &url)
{
    m_filmCharge = !url.isEmpty() && (!url.isLocalFile() || QFileInfo::exists(url.toLocalFile()));
    m_player->setSource(m_filmCharge ? url : QUrl());
    emit pistesChanged();
}

bool Regie::chargerSousTitres(const QUrl &url)
{
    if (url.isEmpty()) {
        m_sousTitresExternes.clear();
        m_nomSousTitresExternes.clear();
        m_sousTitresExternesActifs = false;
        if (!m_texteSousTitreExterne.isEmpty()) {
            m_texteSousTitreExterne.clear();
            emit texteSousTitreExterneChanged();
        }
        emit pistesChanged();
        return true;
    }

    const QString chemin = url.isLocalFile() ? url.toLocalFile() : url.toString();
    QFile f(chemin);
    if (!f.open(QIODevice::ReadOnly)) {
        emit erreur("Impossible d'ouvrir le fichier de sous-titres.");
        return false;
    }

    const QByteArray brut = f.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString contenu = utf8.decode(brut);
    if (utf8.hasError()) {
        QStringDecoder latin1(QStringDecoder::Latin1);
        contenu = latin1.decode(brut);
    }

    contenu.replace("\r\n", "\n");
    contenu.replace('\r', '\n');

    static const QRegularExpression reBloc(R"(\n{2,})");
    static const QRegularExpression reTemps(
        R"((?:(\d{1,2}):)?(\d{2}):(\d{2})[,.](\d{3})\s*-->\s*(?:(\d{1,2}):)?(\d{2}):(\d{2})[,.](\d{3}))"
        );

    auto enMs = [](const QRegularExpressionMatch &m, int offset) -> qint64 {
        const qint64 h = m.captured(offset).toLongLong();
        const qint64 min = m.captured(offset + 1).toLongLong();
        const qint64 sec = m.captured(offset + 2).toLongLong();
        const qint64 ms = m.captured(offset + 3).toLongLong();
        return ((h * 60 + min) * 60 + sec) * 1000 + ms;
    };

    QList<SousTitreCue> cues;
    for (const QString &bloc : contenu.split(reBloc, Qt::SkipEmptyParts)) {
        const QStringList lignes = bloc.split('\n', Qt::SkipEmptyParts);
        for (int i = 0; i < lignes.size(); ++i) {
            const auto match = reTemps.match(lignes.at(i));
            if (match.hasMatch()) {
                const QString texte = formaterSousTitreExterne(lignes.mid(i + 1).join('\n'));
                if (!texte.isEmpty())
                    cues.append({enMs(match, 1), enMs(match, 5), texte});
                break;
            }
        }
    }

    if (cues.isEmpty()) {
        emit erreur("Aucun sous-titre valide trouvé dans ce fichier (.srt / .vtt).");
        return false;
    }

    std::sort(cues.begin(), cues.end(), [](const SousTitreCue &a, const SousTitreCue &b) {
        return a.debutMs < b.debutMs;
    });

    m_sousTitresExternes = std::move(cues);
    m_nomSousTitresExternes = QFileInfo(chemin).fileName();
    m_sousTitresExternesActifs = true;

    // Désactive les sous-titres par défaut du lecteur
    m_player->setActiveSubtitleTrack(-1);
    if (m_videoSink)
        m_videoSink->setSubtitleText(QString());

    majSousTitreExterne(m_player->position());
    emit pistesChanged();
    return true;
}

void Regie::basculerLecture()
{
    if (!m_filmCharge) {
        emit erreur("Aucun film chargé.");
        return;
    }
    if (m_player->playbackState() == QMediaPlayer::PlayingState)
        m_player->pause();
    else
        m_player->play();
}

void Regie::sauter(int secondes)
{
    setPosition(m_player->position() + qint64(secondes) * 1000);
}

void Regie::setPosition(qint64 ms)
{
    m_player->setPosition(qBound<qint64>(0, ms, qMax<qint64>(0, m_player->duration())));
}

void Regie::setVolume(int pourcent)
{
    const qreal curseur = qBound(0, pourcent, 100) / 100.0;
    m_audio->setVolume(float(QAudio::convertVolume(curseur, QAudio::LogarithmicVolumeScale,
                                                   QAudio::LinearVolumeScale)));
}

qint64 Regie::position() const { return m_player->position(); }
qint64 Regie::dureeFilm() const { return m_player->duration(); }
bool Regie::enLecture() const { return m_player->playbackState() == QMediaPlayer::PlayingState; }

QStringList Regie::pistesAudio() const { return nomsPistes(m_player->audioTracks(), "Piste"); }
int Regie::pisteAudioActive() const { return m_player->activeAudioTrack(); }
void Regie::setPisteAudio(int index) { m_player->setActiveAudioTrack(index); }

QStringList Regie::pistesSousTitres() const
{
    QStringList liste = nomsPistes(m_player->subtitleTracks(), "Sous-titres");
    if (!m_sousTitresExternes.isEmpty())
        liste << "Fichier : " + m_nomSousTitresExternes;
    return liste;
}

int Regie::pisteSousTitresActive() const
{
    if (m_sousTitresExternesActifs && !m_sousTitresExternes.isEmpty())
        return m_player->subtitleTracks().size();
    return m_player->activeSubtitleTrack();
}

void Regie::setPisteSousTitres(int index)
{
    const int nbInternes = m_player->subtitleTracks().size();
    if (index >= 0 && index == nbInternes && !m_sousTitresExternes.isEmpty()) {
        m_player->setActiveSubtitleTrack(-1);
        if (m_videoSink)
            m_videoSink->setSubtitleText(QString());
        m_sousTitresExternesActifs = true;
        majSousTitreExterne(m_player->position());
    } else {
        m_sousTitresExternesActifs = false;
        if (!m_texteSousTitreExterne.isEmpty()) {
            m_texteSousTitreExterne.clear();
            emit texteSousTitreExterneChanged();
        }
        m_player->setActiveSubtitleTrack(index);
        if (index < 0 && m_videoSink)
            m_videoSink->setSubtitleText(QString());
    }
}

void Regie::majSousTitreExterne(qint64 ms)
{
    if (!m_sousTitresExternesActifs)
        return;

    QStringList actifs;
    auto it = std::upper_bound(
        m_sousTitresExternes.cbegin(), m_sousTitresExternes.cend(), ms,
        [](qint64 pos, const SousTitreCue &c) { return pos < c.debutMs; }
        );
    while (it != m_sousTitresExternes.cbegin()) {
        --it;
        if (ms <= it->finMs)
            actifs.prepend(it->texte);
        else if (ms - it->finMs > 60000)
            break;
    }

    const QString nouveau = actifs.join('\n');
    if (nouveau != m_texteSousTitreExterne) {
        m_texteSousTitreExterne = nouveau;
        emit texteSousTitreExterneChanged();
    }
}

void Regie::attacherSortieVideo(QObject *sortie)
{
    m_player->setVideoOutput(sortie);

    m_videoSink = sortie ? sortie->property("videoSink").value<QVideoSink *>() : nullptr;
    if (m_videoSink) {
        QVideoSink *sink = m_videoSink.data();
        connect(sink, &QVideoSink::subtitleTextChanged, this, [this, sink] {
            if (m_sousTitresExternesActifs) {
                if (!sink->subtitleText().isEmpty())
                    sink->setSubtitleText(QString());
                return;
            }
            const QString brut = sink->subtitleText();
            const QString propre = nettoyerSousTitreBrut(brut);
            if (propre != brut)
                sink->setSubtitleText(propre);
        });
    }
}

// timer

void Regie::definirTimer(int secondes)
{
    m_timerDuree = qMax(0, secondes);
    if (!m_actif) {
        m_restantMs = qint64(m_timerDuree) * 1000;
        majTexte();
    }
}

void Regie::lancerTimer()
{
    if (m_actif)
        return;
    if (m_restantMs <= 0)
        m_restantMs = qint64(m_timerDuree) * 1000;
    if (m_restantMs <= 0)
        return;

    m_baseMs = m_restantMs;
    m_chrono.restart();
    m_actif = true;
    m_tick.start();
    emit timerChanged();
}

void Regie::pauseTimer()
{
    if (!m_actif)
        return;
    m_restantMs = qMax<qint64>(0, m_baseMs - m_chrono.elapsed());
    m_actif = false;
    m_tick.stop();
    majTexte();
    emit timerChanged();
}

void Regie::basculerTimer()
{
    if (m_actif)
        pauseTimer();
    else
        lancerTimer();
}

void Regie::reinitialiserTimer()
{
    const bool etait = m_actif;
    m_actif = false;
    m_tick.stop();
    m_restantMs = qint64(m_timerDuree) * 1000;
    majTexte();
    if (etait)
        emit timerChanged();
}

void Regie::tick()
{
    if (!m_actif)
        return;

    const qint64 ms = m_baseMs - m_chrono.elapsed();
    if (ms <= 0) {
        m_restantMs = 0;
        m_actif = false;
        m_tick.stop();
        majTexte();
        emit timerChanged();
        emit timerTermine();
        if (m_autoFilm) {
            if (m_filmCharge)
                setScene("film");
            else
                emit erreur("Timer terminé, mais aucun film valide n'est chargé : la scène film n'est pas lancée.");
        }
        return;
    }
    m_restantMs = ms;
    majTexte();
}

double Regie::timerProgression() const
{
    if (m_timerDuree <= 0)
        return 0.0;
    return qBound(0.0, double(m_restantMs) / (double(m_timerDuree) * 1000.0), 1.0);
}

void Regie::majTexte()
{
    const qint64 s = (m_restantMs + 999) / 1000;     // arrondi vers le haut : 00:01 jusqu'au bout
    const int h = int(s / 3600);
    const int m = int((s % 3600) / 60);
    const int sec = int(s % 60);

    m_compte = h > 0
                   ? QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(sec, 2, 10, QChar('0'))
                   : QString("%1:%2").arg(m, 2, 10, QChar('0')).arg(sec, 2, 10, QChar('0'));
    emit compteChanged();
}
