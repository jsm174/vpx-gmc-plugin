// license:GPLv3+

#include "Bcp.h"
#include "Plugin.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>

namespace GMC {

using std::string;

namespace {

class Message final
{
public:
   PSC_IMPLEMENT_REFCOUNT()

   explicit Message(BcpMessage message)
      : m_message(std::move(message))
   {
   }

   string GetCommand() const { return m_message.command; }
   string GetRawMessage() const { return m_message.raw; }
   string GetValue(const string& key) const { return m_message.GetValue(key); }

private:
   BcpMessage m_message;
};

class Controller;
std::set<Controller*> controllers;

std::string Lower(std::string s)
{
   std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return s;
}

// The table names its media controller as an executable (DarkChaos_gmc, darkchaos_gmc.exe...). The same name with a .pck
// extension, next to the table, is the Godot pack to run in process. Matching ignores case, as tables come from Windows.
std::filesystem::path FindPack(const string& executable)
{
   std::filesystem::path name(executable);
   std::filesystem::path dir = name.has_parent_path() && name.is_absolute() ? name.parent_path() : TableDirectory() / name.parent_path();
   string stem = name.filename().string();
   for (const char* ext : { ".exe.lnk", ".lnk", ".exe", ".app", ".x86_64", ".arm64", ".pck" })
   {
      if (Lower(stem).ends_with(ext))
      {
         stem.resize(stem.size() - strlen(ext));
         break;
      }
   }
   const string wanted = Lower(stem + ".pck");
   std::error_code ec;
   for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
      if (entry.is_regular_file(ec) && Lower(entry.path().filename().string()) == wanted)
         return entry.path();
   return {};
}

std::shared_ptr<BcpClient> mediaClient;

class Controller final
{
public:
   PSC_IMPLEMENT_REFCOUNT()

   Controller() { controllers.insert(this); }

   ~Controller()
   {
      controllers.erase(this);
      Disconnect();
   }

   void Connect(int port, const string& executable) { ConnectToBuild(port, executable); }

   void Connect(int port, const string&, const string& project)
   {
      string error;
      if (!project.empty() && LaunchProject(std::filesystem::path(project), error))
         AttachMediaController(port);
      else
      {
         if (!error.empty())
            LOGE(error);
         ConnectToDebug(port);
      }
   }

   void ConnectToBuild(int port, const string& executable)
   {
      if (!executable.empty())
      {
         const auto pack = FindPack(executable);
         if (!pack.empty())
         {
            LaunchPack(pack);
            AttachMediaController(port);
            return;
         }
         LOGE(std::format("No Godot pack found for {} in {}: export the media controller as a .pck with the same name", executable, TableDirectory().string()));
      }
      ConnectToDebug(port);
   }

   void ConnectToDebug(int port)
   {
      if (!ValidPort(port))
         return;
      Disconnect();
      m_client = std::make_shared<BcpClient>(nullptr);
      m_client->Connect(port);
      if (m_logging)
         LOGI(std::format("Connecting to the media controller on port {}", port));
   }

   void Disconnect()
   {
      if (m_client && m_client != mediaClient)
         m_client->Disconnect();
      m_client.reset();
   }

   void Send(const string& line)
   {
      if (!m_client)
         return;
      m_client->Send(line);
      if (m_logging)
         LOGD("Send: " + line);
   }

   void EnableLogging() { m_logging = true; }
   bool GetConnected() const { return m_client && m_client->IsConnected(); }
   string GetLastError() const { return m_client ? m_client->GetLastError() : string(); }

   Message* ReadMessage()
   {
      FlushGodotLog();
      if (!m_client)
         return nullptr;
      ReportError();
      BcpMessage message;
      if (!m_client->Pop(message))
         return nullptr;
      if (m_logging)
         LOGD("Received: " + message.raw);
      return new Message(std::move(message));
   }

   void RegisterDisplay(const string& name, int width, int height, int id, bool isDmd)
   {
      string error;
      if (!AddDisplay(name, width, height, id, isDmd, error))
         LOGE(error);
   }

   void ClearDisplays() { GMC::ClearDisplays(); }

   void LoadBcpScript() { GMC::LoadBcpScript(); }

private:
   static bool ValidPort(int port)
   {
      if (port >= 1 && port <= 65535)
         return true;
      LOGE(std::format("Invalid BCP port {}", port));
      return false;
   }

   void AttachMediaController(int port)
   {
      if (!ValidPort(port))
         return;
      Disconnect();
      if (mediaClient)
         mediaClient->Disconnect();
      mediaClient = std::make_shared<BcpClient>(OnFrame);
      mediaClient->Connect(port);
      m_client = mediaClient;
      if (m_logging)
         LOGI(std::format("Using the media controller running in process on port {}", port));
   }

   void ReportError()
   {
      const string error = m_client->GetLastError();
      if (!error.empty() && error != m_reportedError)
         LOGE(error);
      m_reportedError = error;
   }

   std::shared_ptr<BcpClient> m_client;
   bool m_logging = false;
   string m_reportedError;
};

}

#define PSC_VAR_SET_GMC_Message(variant, value) PSC_VAR_SET_object(Message, variant, value)

PSC_CLASS_START(GMC_Message, Message)
   PSC_PROP_R(string, Command)
   PSC_PROP_R(string, RawMessage)
   PSC_FUNCTION1(string, GetValue, string)
PSC_CLASS_END()

PSC_CLASS_START(GMC_Controller, Controller)
   PSC_FUNCTION2(void, Connect, int, string)
   PSC_FUNCTION3(void, Connect, int, string, string)
   PSC_FUNCTION2(void, ConnectToBuild, int, string)
   PSC_FUNCTION1(void, ConnectToDebug, int)
   PSC_FUNCTION0(void, Disconnect)
   PSC_FUNCTION1(void, Send, string)
   PSC_FUNCTION0(void, EnableLogging)
   PSC_PROP_R(bool, Connected)
   PSC_PROP_R(string, LastError)
   PSC_FUNCTION0(GMC_Message, ReadMessage)
   PSC_FUNCTION5(void, RegisterDisplay, string, int, int, int, bool)
   PSC_FUNCTION0(void, ClearDisplays)
   PSC_FUNCTION0(void, LoadBcpScript)
PSC_CLASS_END()

namespace {

constexpr const char* kOverrides[] = { "GMC.Controller" };

}

void RegisterScriptClasses()
{
   if (!scriptApi)
      return;
   RegisterGMC_Message([](ScriptClassDef* scd) { scriptApi->RegisterScriptClass(scd); });
   RegisterGMC_Controller([](ScriptClassDef* scd) { scriptApi->RegisterScriptClass(scd); });
   GMC_Controller_SCD->CreateObject = []() { return static_cast<void*>(new Controller()); };
   scriptApi->SubmitTypeLibrary(endpointId);
   for (const char* name : kOverrides)
      scriptApi->SetCOMObjectOverride(name, GMC_Controller_SCD);
}

void UnregisterScriptClasses()
{
   if (!scriptApi)
      return;
   for (const char* name : kOverrides)
      scriptApi->SetCOMObjectOverride(name, nullptr);
   UnregisterGMC_Controller([](ScriptClassDef* scd) { scriptApi->UnregisterScriptClass(scd); });
   UnregisterGMC_Message([](ScriptClassDef* scd) { scriptApi->UnregisterScriptClass(scd); });
}

namespace {

bool bcpScriptLoaded = false;

}

// Only when the table asks for it: GLF holds the same client under the same names, and a script cannot define them twice
void LoadBcpScript()
{
   if (bcpScriptLoaded || !vpxApi)
      return;
   std::error_code ec;
   std::filesystem::path file = TableDirectory() / "vpx-bcp.vbs";
   if (!std::filesystem::is_regular_file(file, ec))
      file = AssetsDirectory() / "vpx-bcp.vbs";
   std::ifstream input(file, std::ios::binary);
   if (!input)
   {
      LOGE(std::format("vpx-bcp.vbs is missing from the plugin assets ({})", file.string()));
      return;
   }
   const std::string script((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
   bcpScriptLoaded = true;
   vpxApi->RunScript(script.c_str());
   LOGI(std::format("vpx-bcp.vbs added to the table script ({})", file.string()));
}

void UnloadBcpScript() { bcpScriptLoaded = false; }

void CloseMediaController()
{
   if (mediaClient)
      mediaClient->Disconnect();
   mediaClient.reset();
}

void DisconnectControllers()
{
   for (Controller* controller : controllers)
      controller->Disconnect();
}

}
