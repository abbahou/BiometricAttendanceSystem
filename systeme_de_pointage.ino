#include <WiFi.h>
#include <Adafruit_Fingerprint.h>
#include <LittleFS.h>
#include <ESP_Mail_Client.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

#define RX_PIN 16 // RX du capteur connecté à GPIO16
#define TX_PIN 17 // TX du capteur connecté à GPIO17

// Pins pour les LEDs
#define GREEN_LED_PIN 4 // LED verte
#define RED_LED_PIN 5   // LED rouge

// Initialisation du capteur d'empreinte
HardwareSerial mySerial(1); // Utilisation du port série 1
Adafruit_Fingerprint finger(&mySerial);

// Initialisation de l'écran LCD I2C (adresse 0x27 et écran 16x2)
LiquidCrystal_I2C lcd(0x27, 16, 2);

// Configuration WiFi
#define WIFI_SSID "Abdo12"
#define WIFI_PASSWORD "pawwsor"

// Configuration SMTP
#define SMTP_HOST "smtp.gmail.com"
#define SMTP_PORT 465
#define EMAIL_SENDER "email"
#define EMAIL_PASSWORD ""
#define EMAIL_RECIPIENT "email"

// Objet SMTP
SMTPSession smtp;

// Tableau pour stocker jusqu'à 127 utilisateurs (IDs 1–127)
String userNames[128];

//-------------------------------------------------------------------------
// Crée le fichier de log s'il n'existe pas encore
//-------------------------------------------------------------------------
void ensureLogExists()
{
  if (LittleFS.exists("/presence_log.txt"))
  {
    File f = LittleFS.open("/presence_log.txt", FILE_WRITE);
    if (f)
      f.close();
  }
}

//-------------------------------------------------------------------------
// Connection au Wi-Fi avec timeout et yield pour le WDT
//-------------------------------------------------------------------------
void connectWiFi()
{
  Serial.println("════════════════════════════════════");
  Serial.print("🌐 Connexion WiFi à ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000)
  {
    Serial.print(".");
    delay(500);
    yield(); // laisse le WDT tranquille
  }

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.println("\n✅ WiFi connecté!");
    Serial.println("📍 Adresse IP: " + WiFi.localIP().toString());
  }
  else
  {
    Serial.println("\n❌ Échec de connexion WiFi");
  }
  Serial.println("════════════════════════════════════");
}

//-------------------------------------------------------------------------
// Initialisation de LittleFS (format si besoin) + création du log
//-------------------------------------------------------------------------
void initFileSystem()
{
  Serial.println("📂 Initialisation stockage...");
  if (!LittleFS.begin(true))
  { // true = format on fail
    Serial.println("❌ LittleFS échec de montage — formatage...");
    LittleFS.format();
    if (!LittleFS.begin(true))
    {
      Serial.println("⚠️ ERREUR CRITIQUE: LittleFS toujours en échec!");
      while (1)
      {
        yield();
      }
    }
  }
  Serial.println("✅ Système de fichiers prêt");
  ensureLogExists();
}

//-------------------------------------------------------------------------
// Associe un nom à un ID et l'enregistre dans /users.txt
//-------------------------------------------------------------------------
void associateNameWithID(int id, const String &name)
{
  if (id < 1 || id > 127)
  {
    Serial.println("❌ ID invalide (doit être entre 1-127)");
    return;
  }
  userNames[id] = name;
  Serial.printf("👤 Nom '%s' associé à l'ID #%d\n", name.c_str(), id);

  File f = LittleFS.open("/users.txt", FILE_APPEND);
  if (f)
  {
    f.printf("%d: %s\n", id, name.c_str());
    f.close();
  }
  else
  {
    Serial.println("❌ Erreur d'écriture dans users.txt");
  }
}

//-------------------------------------------------------------------------
// Ajoute une ligne horodatée dans le fichier de présence
//-------------------------------------------------------------------------
void logUser(const String &name)
{
  File f = LittleFS.open("/presence_log.txt", FILE_APPEND);
  if (!f)
  {
    Serial.println("❌ Impossible d'ouvrir le fichier presence_log.txt");
    return;
  }
  String ts = String(millis() / 1000);
  f.printf("%s: %s\n", ts.c_str(), name.c_str());
  f.close();
  Serial.printf("✅ Présence de '%s' enregistrée avec succès\n", name.c_str());
}

//-------------------------------------------------------------------------
// Affiche le contenu d'un fichier sur le port série
//-------------------------------------------------------------------------
void readFile(const char *path)
{
  File f = LittleFS.open(path, FILE_READ);
  if (!f)
  {
    Serial.printf("❌ Erreur d'ouverture du fichier %s\n", path);
    return;
  }
  Serial.printf("\n📋 Contenu de %s 📋\n", path);
  Serial.println("════════════════════════════════════");
  while (f.available())
  {
    Serial.println(f.readStringUntil('\n'));
    yield();
  }
  f.close();
  Serial.println("════════════════════════════════════");
}

//-------------------------------------------------------------------------
// Procédure d'enrollment d'empreinte
//-------------------------------------------------------------------------
uint8_t enrollFingerprint()
{
  int id;
  String name;
  const int MAX_ATTEMPTS = 3;
  int attempts = 0;

  // --- Lecture de l'ID ---
  Serial.println("\n📝 ENROLLMENT DE NOUVELLE EMPREINTE");
  Serial.println("Entrez ID (1–127):");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Nouvel utilisateur");
  lcd.setCursor(0, 1);
  lcd.print("Entrez ID:");

  while (!Serial.available())
  {
    delay(100);
    yield();
  }
  id = Serial.readStringUntil('\n').toInt();
  if (id < 1 || id > 127)
  {
    Serial.println("❌ ID invalide (doit être entre 1-127)");
    lcd.clear();
    lcd.print("ID invalide!");
    lcd.setCursor(0, 1);
    lcd.print("(1-127 requis)");
    delay(2000);
    return -1;
  }

  // --- Lecture du nom ---
  Serial.println("Entrez nom utilisateur:");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("ID: " + String(id));
  lcd.setCursor(0, 1);
  lcd.print("Entrez nom:");

  while (!Serial.available())
  {
    delay(100);
    yield();
  }
  name = Serial.readStringUntil('\n');
  name.trim();
  if (name.isEmpty())
  {
    Serial.println("❌ Nom invalide (ne peut être vide)");
    lcd.clear();
    lcd.print("Nom invalide!");
    lcd.setCursor(0, 1);
    lcd.print("Reessayez...");
    delay(2000);
    return -1;
  }

  // --- Capture et stockage ---
  Serial.printf("📌 Enrollment ID #%d pour '%s'\n", id, name.c_str());
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Enrollment #" + String(id));
  lcd.setCursor(0, 1);
  lcd.print(name);
  delay(1500);

  while (attempts < MAX_ATTEMPTS)
  {
    attempts++;
    Serial.printf("🔄 Tentative %d/%d\n", attempts, MAX_ATTEMPTS);
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Tentative " + String(attempts) + "/" + String(MAX_ATTEMPTS));
    delay(800);
    yield();

    // Première image
    Serial.println("👇 Placez votre doigt sur le capteur...");
    lcd.setCursor(0, 1);
    lcd.print("Placez doigt");
    while (finger.getImage() != FINGERPRINT_OK)
    {
      delay(100);
      yield();
    }
    finger.image2Tz(1);

    // Retrait
    Serial.println("👆 Retirez votre doigt...");
    lcd.setCursor(0, 1);
    lcd.print("Retirez doigt  ");
    while (finger.getImage() != FINGERPRINT_NOFINGER)
    {
      delay(100);
      yield();
    }
    delay(500);
    yield();

    // Seconde image
    Serial.println("👇 Replacez le même doigt...");
    lcd.setCursor(0, 1);
    lcd.print("Replacez doigt  ");
    while (finger.getImage() != FINGERPRINT_OK)
    {
      delay(100);
      yield();
    }
    finger.image2Tz(2);

    // Création du modèle
    if (finger.createModel() != FINGERPRINT_OK)
    {
      Serial.println("❌ Empreintes non identiques. Réessayez.");
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Non identiques!");
      lcd.setCursor(0, 1);
      lcd.print("Reessayez...");
      delay(1200);
      continue;
    }

    // Stockage
    if (finger.storeModel(id) != FINGERPRINT_OK)
    {
      Serial.println("❌ Erreur de stockage de l'empreinte");
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Erreur stockage");
      lcd.setCursor(0, 1);
      lcd.print("Reessayez SVP");
      delay(1500);
      return -1;
    }

    associateNameWithID(id, name);
    Serial.println("✅ Enrollment réussi!");
    Serial.printf("👤 Utilisateur '%s' ajouté avec ID #%d\n", name.c_str(), id);

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Enregistrement");
    lcd.setCursor(0, 1);
    lcd.print("reussi! ✓");

    digitalWrite(GREEN_LED_PIN, HIGH);
    delay(1500);
    digitalWrite(GREEN_LED_PIN, LOW);
    return id;
  }

  Serial.println("⚠️ Trop de tentatives incorrectes.");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Trop d'erreurs");
  lcd.setCursor(0, 1);
  lcd.print("Enrollment annule");
  delay(1500);
  return -1;
}

//-------------------------------------------------------------------------
// Envoi du fichier de log par email
//-------------------------------------------------------------------------
void sendPresenceLogEmail()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("❌ Pas de connexion WiFi pour l'envoi d'email");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Email impossible");
    lcd.setCursor(0, 1);
    lcd.print("WiFi deconnecte");
    delay(1500);
    return;
  }

  if (!LittleFS.exists("/presence_log.txt"))
  {
    Serial.println("❌ Fichier de log absent");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Fichier log");
    lcd.setCursor(0, 1);
    lcd.print("introuvable");
    delay(1500);
    return;
  }

  File f = LittleFS.open("/presence_log.txt", FILE_READ);
  size_t sz = f.size();
  if (sz == 0)
  {
    Serial.println("⚠️ Fichier log vide. Rien à envoyer.");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Fichier log");
    lcd.setCursor(0, 1);
    lcd.print("est vide");
    f.close();
    delay(1500);
    return;
  }

  // Configuration session
  ESP_Mail_Session session;
  session.server.host_name = SMTP_HOST;
  session.server.port = SMTP_PORT;
  session.login.email = EMAIL_SENDER;
  session.login.password = EMAIL_PASSWORD;
  session.time.ntp_server = "pool.ntp.org";
  session.time.gmt_offset = 1;

  Serial.println("📧 Connexion au serveur SMTP...");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Connexion");
  lcd.setCursor(0, 1);
  lcd.print("serveur mail...");

  if (!smtp.connect(&session))
  {
    Serial.println("❌ Erreur de connexion SMTP");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Echec connexion");
    lcd.setCursor(0, 1);
    lcd.print("serveur mail");
    delay(1500);
    return;
  }

  // Message
  SMTP_Message msg;
  msg.sender.name = "ESP32";
  msg.sender.email = EMAIL_SENDER;
  msg.subject = "Rapport de Présence";
  msg.addRecipient("Destinataire", EMAIL_RECIPIENT);
  msg.text.content = "Bonjour,\n\nVeuillez trouver ci-joint le rapport de présence.\n\nCordialement,\nVotre système de gestion par empreinte.";

  // Pièce jointe
  SMTP_Attachment att;
  att.descr.filename = "presence_log.txt";
  att.descr.mime = "text/plain";
  att.file.path = "/presence_log.txt";
  att.file.storage_type = esp_mail_file_storage_type_flash;
  msg.addAttachment(att);

  Serial.println("📤 Envoi de l'email en cours...");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Envoi email");
  lcd.setCursor(0, 1);
  lcd.print("En cours...");

  if (!MailClient.sendMail(&smtp, &msg))
  {
    Serial.printf("❌ Erreur d'envoi: %s\n", smtp.errorReason().c_str());
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Echec envoi!");
    lcd.setCursor(0, 1);
    lcd.print(smtp.errorReason().c_str());
    delay(2000);
  }
  else
  {
    Serial.println("✅ Email envoyé avec succès!");
    Serial.printf("📧 Envoyé à: %s\n", EMAIL_RECIPIENT);
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Email envoye!");
    lcd.setCursor(0, 1);
    lcd.print("Avec succes ✓");
    delay(1500);
  }
  smtp.closeSession();
}

//-------------------------------------------------------------------------
// Recherche d'empreinte et renvoi de l'ID (ou -1 si non trouvée)
//-------------------------------------------------------------------------
int detectFingerprint()
{
  if (finger.getImage() != FINGERPRINT_OK)
    return -1;
  finger.image2Tz();
  if (finger.fingerSearch() == FINGERPRINT_OK)
  {
    return finger.fingerID;
  }
  return -1;
}

//-------------------------------------------------------------------------
// Charge les paires ID:nom depuis /users.txt
//-------------------------------------------------------------------------
void loadUserNames()
{
  Serial.println("👥 Chargement des utilisateurs...");
  File f = LittleFS.open("/users.txt", FILE_READ);
  if (!f)
  {
    Serial.println("⚠️ Fichier users.txt introuvable");
    return;
  }

  int count = 0;
  while (f.available())
  {
    String line = f.readStringUntil('\n');
    int sep = line.indexOf(':');
    if (sep > 0)
    {
      int id = line.substring(0, sep).toInt();
      String n = line.substring(sep + 2);
      if (id > 0 && id < 128)
      {
        userNames[id] = n;
        count++;
      }
    }
    yield();
  }
  f.close();
  Serial.printf("✅ %d utilisateurs chargés\n", count);
}

//-------------------------------------------------------------------------
// Vérifie si un ID est déjà dans le capteur
//-------------------------------------------------------------------------
void checkFingerprint(int id)
{
  if (finger.loadModel(id) == FINGERPRINT_OK)
  {
    Serial.printf("👍 Empreinte #%d existe déjà dans la base\n", id);
  }
  else
  {
    Serial.printf("👎 Empreinte #%d ABSENTE de la base\n", id);
  }
}

//-------------------------------------------------------------------------
// Setup initial
//-------------------------------------------------------------------------
void setup()
{
  Serial.begin(115200);
  delay(500);

  Serial.println("\n\n");
  Serial.println("════════════════════════════════════");
  Serial.println("🔐 SYSTÈME D'AUTHENTIFICATION PAR EMPREINTE");
  Serial.println("════════════════════════════════════");

  // Initialisation LCD
  Wire.begin();
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Demarrage...");

  // Initialisation LEDs
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  digitalWrite(GREEN_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, LOW);

  // Connexion WiFi
  lcd.setCursor(0, 1);
  lcd.print("WiFi...");
  connectWiFi();

  // Initialisation du système de fichiers
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Initialisation");
  lcd.setCursor(0, 1);
  lcd.print("stockage...");
  initFileSystem();

  // Initialisation du capteur d'empreinte
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Capteur");
  lcd.setCursor(0, 1);
  lcd.print("empreinte...");

  Serial.println("🔍 Initialisation du capteur d'empreinte...");
  mySerial.begin(57600, SERIAL_8N1, RX_PIN, TX_PIN);

  if (!finger.verifyPassword())
  {
    Serial.println("❌ ERREUR CRITIQUE: Capteur d'empreinte non détecté!");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("ERREUR CAPTEUR");
    lcd.setCursor(0, 1);
    lcd.print("Verification...");
    while (1)
    {
      yield();
    }
  }

  Serial.println("✅ Capteur d'empreinte initialisé");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Capteur OK ✓");

  // Chargement des utilisateurs
  lcd.setCursor(0, 1);
  lcd.print("Chargement...");
  loadUserNames();

  // Exemples de noms au démarrage
  Serial.println("👥 Ajout des utilisateurs par défaut...");
  associateNameWithID(1, "Alice");
  associateNameWithID(2, "Bob");
  associateNameWithID(3, "Charlie");
  associateNameWithID(77, "Ansar");
  associateNameWithID(100, "Abdelhamid");

  Serial.println("🚀 Système prêt!");
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Systeme pret!");
  lcd.setCursor(0, 1);
  lcd.print("------v1.2------");
  delay(1500);
}

//-------------------------------------------------------------------------
// Boucle principale : scanner, enroller, afficher, envoyer mail
//-------------------------------------------------------------------------
void loop()
{
  Serial.println("\n════════════════════════════════════");
  Serial.println("📋 MENU PRINCIPAL:");
  Serial.println("S = Scanner une empreinte");
  Serial.println("E= Enregistrer nouvelle empreinte");
  Serial.println("SHOW = Afficher journal de présence");
  Serial.println("SEND = Envoyer journal par email");
  Serial.println("════════════════════════════════════");

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("S:Scan E:Enreg");
  lcd.setCursor(0, 1);
  lcd.print("SHOW:Log SEND:Mail");

  while (!Serial.available())
  {
    static int pos = 0;
    static unsigned long lastBlink = 0;

    if (millis() - lastBlink > 500)
    {
      lastBlink = millis();
      lcd.setCursor(15, 0);
      lcd.print(pos % 2 == 0 ? ">" : " ");
      pos++;
    }

    delay(100);
    yield();
  }

  String cmd = Serial.readStringUntil('\n');
  cmd.trim();

  if (cmd.equalsIgnoreCase("S"))
  {
    Serial.println("🔍 Mode scan d'empreinte activé");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Mode scan");
    lcd.setCursor(0, 1);
    lcd.print("Placez doigt...");

    delay(500);
    yield();
    int id = detectFingerprint();

    if (id > 0 && !userNames[id].isEmpty())
    {
      Serial.printf("✅ Empreinte reconnue! ID #%d\n", id);
      Serial.printf("👤 Utilisateur: %s\n", userNames[id].c_str());

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Identifie! ✓");
      lcd.setCursor(0, 1);
      lcd.print(userNames[id]);

      logUser(userNames[id]);
      digitalWrite(GREEN_LED_PIN, HIGH);
      delay(1200);
      digitalWrite(GREEN_LED_PIN, LOW);

      Serial.println("📩 Tapez SEND pour envoyer le journal par email");
    }
    else
    {
      Serial.println("❌ Empreinte non reconnue");
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Non identifie!");
      lcd.setCursor(0, 1);
      lcd.print("Acces refuse");

      digitalWrite(RED_LED_PIN, HIGH);
      delay(1200);
      digitalWrite(RED_LED_PIN, LOW);
    }
  }
  else if (cmd.equalsIgnoreCase("E"))
  {
    enrollFingerprint();
  }
  else if (cmd.equalsIgnoreCase("SHOW"))
  {
    Serial.println("📋 Affichage du journal de présence:");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Affichage log");
    lcd.setCursor(0, 1);
    lcd.print("sur console...");

    readFile("/presence_log.txt");

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Log affiche");
    lcd.setCursor(0, 1);
    lcd.print("sur console ✓");
    delay(1200);
  }
  else if (cmd.equalsIgnoreCase("SEND"))
  {
    Serial.println("📧 Préparation envoi du journal par email");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Preparation");
    lcd.setCursor(0, 1);
    lcd.print("envoi email...");

    sendPresenceLogEmail();
  }
  else
  {
    Serial.println("❓ Commande inconnue: " + cmd);
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Commande");
    lcd.setCursor(0, 1);
    lcd.print("inconnue!");
    delay(1000);
  }
}