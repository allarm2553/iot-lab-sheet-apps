/**
 * Web App for Lab 4.2: Embedded Web Server & Interactive IoT Dashboard
 * Gold Standard Standalone GAS Backend (Auto-Grading & Sheet Logger)
 */

var TARGET_SPREADSHEET_ID = "";

function getTargetSpreadsheet() {
  if (typeof TARGET_SPREADSHEET_ID !== 'undefined' && TARGET_SPREADSHEET_ID && TARGET_SPREADSHEET_ID.trim().length > 0) {
    var rawId = TARGET_SPREADSHEET_ID.trim();
    if (rawId.indexOf('http') !== -1) {
      var match = rawId.match(/\/d\/([a-zA-Z0-9-_]+)/);
      if (match) rawId = match[1];
    }
    try {
      return SpreadsheetApp.openById(rawId);
    } catch (e) {
      console.warn("ไม่สามารถเปิด Spreadsheet ตาม TARGET_SPREADSHEET_ID ได้:", e);
    }
  }
  try {
    return SpreadsheetApp.getActiveSpreadsheet();
  } catch (err) {
    return null;
  }
}

const SHEET_NAME = "Lab 4.2 Submissions";
const DRIVE_FOLDER_NAME = "Lab 4.2 Attachments";

const quizKeys = {
  quiz1: "1b",
  quiz2: "2a",
  quiz3: "3c",
  quiz4: "4b",
  quiz5: "5a"
};

function doGet(e) {
  if (e && e.parameter && (e.parameter.action === 'testConnection' || e.parameter.action === 'ping' || e.parameter.format === 'json')) {
    return ContentService.createTextOutput(JSON.stringify({
      status: 'success',
      message: 'เชื่อมต่อ Google Apps Script (Lab 4.2: Web Server & Dashboard) สำเร็จพร้อมใช้งาน!'
    })).setMimeType(ContentService.MimeType.JSON);
  }

  var html = '<!DOCTYPE html><html><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width, initial-scale=1">' +
    '<title>IoT Lab 4.2 Web App - พร้อมใช้งาน</title>' +
    '<style>body{font-family:system-ui,sans-serif;background:#0b1120;color:#f8fafc;display:flex;align-items:center;justify-content:center;min-height:100vh;margin:0;padding:1.25rem;}' +
    '.card{background:#1e293b;border:1px solid #334155;padding:2rem;border-radius:16px;text-align:center;max-width:520px;}' +
    '.badge{background:rgba(16,185,129,0.15);color:#34d399;border:1px solid rgba(16,185,129,0.4);padding:0.4rem 1rem;border-radius:999px;font-weight:600;display:inline-block;margin-bottom:1rem;}' +
    'h2{color:#38bdf8;margin:0 0 0.75rem;}p{color:#94a3b8;line-height:1.6;}</style></head><body>' +
    '<div class="card"><div class="badge">✓ เชื่อมต่อสำเร็จ (Active)</div>' +
    '<h2>Google Apps Script API (Lab 4.2) พร้อมทำงาน</h2>' +
    '<p>ใบงานที่ 4.2: การสร้างระบบ Web Server พร้อม Interactive Dashboard บน ESP32 / ESP8266</p></div></body></html>';
  return HtmlService.createHtmlOutput(html).setTitle('IoT Lab 4.2 Web App');
}

function submitLabData(formObject) {
  try {
    const ss = getTargetSpreadsheet();
    if (!ss) throw new Error("ไม่พบ Google Spreadsheet ปลายทาง");
    let sheet = ss.getSheetByName(SHEET_NAME);
    if (!sheet) {
      sheet = ss.insertSheet(SHEET_NAME);
      const headers = [
        "Timestamp", "รหัสนักศึกษา", "ชื่อ-นามสกุล", "กลุ่ม/ห้อง", "วันที่ทำแล็บ",
        "คะแนนรวม (เต็ม 10.0)", "Blanks (1.5)", "Quiz (2.0)",
        "Challenge (2.5)", "Questions (2.5)", "Attachments (1.0)", "Conclusion (0.5)",
        "Quiz 1", "Quiz 2", "Quiz 3", "Quiz 4", "Quiz 5",
        "Blank 1", "Blank 2", "Blank 3", "Blank 4", "Blank 5",
        "Challenge Code", "Control Logic",
        "Question 1", "Question 2", "Question 3",
        "Conclusion", "Screenshot URL", "Code File URL"
      ];
      sheet.appendRow(headers);
      sheet.setFrozenRows(1);
      sheet.getRange(1, 1, 1, headers.length).setFontWeight("bold").setBackground("#1e293b").setFontColor("#f8fafc");
    }

    // 1. Blanks (1.5 pts)
    let blanksScore = 0;
    if (/LittleFS\.open\s*\(\s*path\s*,\s*["']r["']\s*\)/i.test(formObject.codeBlank1 || "")) blanksScore += 0.3;
    if (/server\.streamFile\s*\(\s*file\s*,\s*(contentType|getContentType)/i.test(formObject.codeBlank2 || "")) blanksScore += 0.3;
    if (/server\.on\s*\(\s*["']\/api\/dashboard["']\s*,\s*HTTP_GET/i.test(formObject.codeBlank3 || "")) blanksScore += 0.3;
    if (/server\.on\s*\(\s*["']\/api\/control["']\s*,\s*HTTP_POST/i.test(formObject.codeBlank4 || "")) blanksScore += 0.3;
    if (/fetch\s*\(\s*['"]\/api\/dashboard['"]\s*\)/i.test(formObject.codeBlank5 || "")) blanksScore += 0.3;

    // 2. Quiz (2.0 pts)
    let quizScore = 0;
    for (let i = 1; i <= 5; i++) {
      if ((formObject["quiz" + i] || "").trim().toLowerCase() === quizKeys["quiz" + i]) quizScore += 0.4;
    }

    // 3. Challenge Code (2.5 pts)
    let challengeScore = 0;
    const code = (formObject.challengeCode || "").trim();
    if (code.length >= 40) {
      if (/LittleFS/i.test(code)) challengeScore += 0.5;
      if (/server\.on|handleDashboard|handleControl/i.test(code)) challengeScore += 0.5;
      if (/JsonDocument|serializeJson|deserializeJson/i.test(code)) challengeScore += 0.5;
      if (/autoMode|tempThreshold|humThreshold|fanState|pumpState|mistState/i.test(code)) challengeScore += 0.5;
      if (/isnan|RSSI|getFreeHeap|uptime/i.test(code)) challengeScore += 0.5;
    }

    // 4. Questions (2.5 pts)
    let qScore = 0;
    if ((formObject.question1 || "").trim().length > 10) qScore += 0.85;
    if ((formObject.question2 || "").trim().length > 10) qScore += 0.85;
    if ((formObject.question3 || "").trim().length > 10) qScore += 0.80;

    // 5. Attachments (1.0 pt)
    let attScore = 0;
    let screenshotUrl = "ไม่มีไฟล์แนบ";
    let codeFileUrl = "ไม่มีไฟล์แนบ";
    const folder = getOrCreateFolder_(DRIVE_FOLDER_NAME);
    if (formObject.screenshotBase64 && formObject.screenshotName) {
      screenshotUrl = saveBase64File_(folder, formObject.screenshotBase64, formObject.studentId + "_dashboard_" + formObject.screenshotName);
      attScore += 0.5;
    }
    if (formObject.codeFileBase64 && formObject.codeFileName) {
      codeFileUrl = saveBase64File_(folder, formObject.codeFileBase64, formObject.studentId + "_code_" + formObject.codeFileName);
      attScore += 0.5;
    }

    // 6. Conclusion (0.5 pt)
    let concScore = (formObject.conclusion || "").trim().length >= 80 ? 0.5 : ((formObject.conclusion || "").trim().length > 15 ? 0.25 : 0);

    const totalScore = Number((blanksScore + quizScore + challengeScore + qScore + attScore + concScore).toFixed(2));

    sheet.appendRow([
      new Date(),
      "'" + (formObject.studentId || ""),
      formObject.studentName || "",
      "'" + (formObject.studentGroup || ""),
      formObject.labDate || "",
      totalScore, blanksScore.toFixed(2), quizScore.toFixed(2),
      challengeScore.toFixed(2), qScore.toFixed(2), attScore.toFixed(2), concScore.toFixed(2),
      formObject.quiz1 || "", formObject.quiz2 || "", formObject.quiz3 || "", formObject.quiz4 || "", formObject.quiz5 || "",
      formObject.codeBlank1 || "", formObject.codeBlank2 || "", formObject.codeBlank3 || "", formObject.codeBlank4 || "", formObject.codeBlank5 || "",
      formObject.challengeCode || "", formObject.controlLogic || "",
      formObject.question1 || "", formObject.question2 || "", formObject.question3 || "",
      formObject.conclusion || "", screenshotUrl, codeFileUrl
    ]);

    return {
      status: "success",
      score: totalScore,
      message: "บันทึกผลใบงานที่ 4.2 สำเร็จ! คะแนนประเมินเบื้องต้น: " + totalScore + " / 10.0"
    };
  } catch (err) {
    return { status: "error", message: err.toString() };
  }
}

function doPost(e) {
  try {
    const data = JSON.parse(e.postData.contents);
    if (data.action === 'clearStudentLock' || data.action === 'clearStudent') {
      var sId = String(data.studentId || '').trim();
      var ss = getTargetSpreadsheet();
      var sh = ss ? ss.getSheetByName(SHEET_NAME) : null;
      if (sId && sh) {
        var vals = sh.getDataRange().getValues();
        for (var r = vals.length - 1; r >= 1; r--) {
          if (String(vals[r][1] || '').trim().replace(/^'/, '') === sId) {
            sh.deleteRow(r + 1);
          }
        }
      }
      return ContentService.createTextOutput(JSON.stringify({ status: 'success', message: 'ปลดล็อกเรียบร้อยแล้ว' }))
        .setMimeType(ContentService.MimeType.JSON);
    }
    const result = submitLabData(data);
    return ContentService.createTextOutput(JSON.stringify(result)).setMimeType(ContentService.MimeType.JSON);
  } catch (err) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: err.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}

function getOrCreateFolder_(folderName) {
  const folders = DriveApp.getFoldersByName(folderName);
  return folders.hasNext() ? folders.next() : DriveApp.createFolder(folderName);
}

function saveBase64File_(folder, base64Data, fileName) {
  const parts = base64Data.split(",");
  const mime = (parts[0].match(/:(.*?);/) || [])[1] || "application/octet-stream";
  const bytes = Utilities.base64Decode(parts[1] || parts[0]);
  const blob = Utilities.newBlob(bytes, mime, fileName);
  const file = folder.createFile(blob);
  file.setSharing(DriveApp.Access.ANYONE_WITH_LINK, DriveApp.Permission.VIEW);
  return file.getUrl();
}
