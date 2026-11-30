// @file TST_includeRule.h
// @brief Checks the #include lines of core/inc and core/src against the module include rule (06-ui-layout, section 6).
#pragma once

#include "UnitTest.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// The include rule: a module includes only the modules in its "may include" list,
// QtGui only where the table allows it, and only ui includes QtWidgets and the
// widget libraries (RibbonWidget, QtLLM, AppSettings, ScriptHostWidgets). The ScriptHost engine headers (ScriptEngine.h,
// ScriptMethod.h, ScriptExtension.h, ...) are for commands and ui only (T-202, D-065 Q12).
// CS_CORE_DIR, CS_QT_INCLUDE_DIR, CS_UI_LIBRARY_INCLUDE_DIRS and CS_SCRIPT_ENGINE_INCLUDE_DIR come from the CMakeLists.txt.
class IncludeRule
{
public:
	IncludeRule()
		: m_coreDir(std::filesystem::path(CS_CORE_DIR).lexically_normal())
	{
		const std::filesystem::path qtInclude(CS_QT_INCLUDE_DIR);
		addHeaders(m_guiHeaders, qtInclude / "QtGui", false);
		addHeaders(m_widgetHeaders, qtInclude / "QtWidgets", false);
		std::stringstream libraryDirs(CS_UI_LIBRARY_INCLUDE_DIRS);
		for (std::string dir; std::getline(libraryDirs, dir, '|');)
			addHeaders(m_widgetHeaders, dir, true);
		addHeaders(m_scriptEngineHeaders, CS_SCRIPT_ENGINE_INCLUDE_DIR, true);
	}

	const std::filesystem::path& coreDir() const { return m_coreDir; }

	// Header folders that could not be read. The rule can't be checked without them.
	const std::vector<std::string>& missingDirs() const { return m_missingDirs; }

	// Module folder of a file under core/inc or core/src; "" for the template files at the top level.
	std::string moduleOf(const std::filesystem::path& file) const
	{
		for (const char* root : { "inc", "src" })
		{
			const std::filesystem::path relative = file.lexically_normal().lexically_relative(m_coreDir / root);
			if (!relative.empty() && *relative.begin() != ".." && std::distance(relative.begin(), relative.end()) > 1)
				return relative.begin()->string();
		}
		return "";
	}

	// Returns one message per #include line in `content` that `module` may not use.
	// `fileDir` is the folder of the file: quoted includes are resolved against it and core/inc, like the compiler does.
	std::vector<std::string> check(const std::string& module, const std::filesystem::path& fileDir, const std::string& content) const
	{
		const auto rule = s_rules.find(module);
		if (rule == s_rules.end())
			return { "unknown module folder \"" + module + "\" (not in 06-ui-layout, section 6)" };

		static const std::regex includeLine(R"(^\s*#\s*include\s*([<"])([^>"]+)[>"])");
		std::vector<std::string> violations;
		std::istringstream lines(content);
		for (std::string line; std::getline(lines, line);)
		{
			std::smatch match;
			if (!std::regex_search(line, match, includeLine))
				continue;
			const std::string include = match[2].str();
			const std::string reason = violation(module, rule->second, fileDir, include, match[1].str() == "\"");
			if (!reason.empty())
				violations.push_back(module + " may not include \"" + include + "\": " + reason);
		}
		return violations;
	}

private:
	struct Rule
	{
		std::set<std::string> modules;	// other modules it may include
		bool gui;						// may include QtGui
		bool widgets;					// may include QtWidgets and the widget libraries
		bool scriptEngine;				// may include the ScriptHost engine (not its widgets)
	};

	std::string violation(const std::string& module, const Rule& rule, const std::filesystem::path& fileDir, const std::string& include, bool quoted) const
	{
		std::vector<std::filesystem::path> searchDirs{ m_coreDir / "inc" };
		if (quoted)
			searchDirs.insert(searchDirs.begin(), fileDir);
		for (const std::filesystem::path& dir : searchDirs)
		{
			const std::filesystem::path target = dir / include;
			if (!std::filesystem::is_regular_file(target))
				continue;
			const std::string other = moduleOf(target);
			if (other.empty() || other == module || rule.modules.count(other))
				return "";
			return "module " + other + " is not in its may-include list";
		}

		const std::string qtModule = include.substr(0, include.find('/'));
		if (!rule.widgets && (qtModule == "QtWidgets" || m_widgetHeaders.count(include)))
			return "QtWidgets and the widget libraries are for ui only";
		if (!rule.scriptEngine && m_scriptEngineHeaders.count(include))
			return "the ScriptHost engine is for commands and ui only";
		if (!rule.gui && (qtModule == "QtGui" || m_guiHeaders.count(include)))
			return "QtGui is not allowed in this module";
		return "";
	}

	// Collects the header names of `dir` as they would be written in an #include.
	void addHeaders(std::set<std::string>& headers, const std::filesystem::path& dir, bool recursive)
	{
		if (!std::filesystem::is_directory(dir))
		{
			m_missingDirs.push_back(dir.string());
			return;
		}
		if (recursive)
		{
			for (const auto& entry : std::filesystem::recursive_directory_iterator(dir))
				if (entry.is_regular_file())
					headers.insert(entry.path().lexically_relative(dir).generic_string());
		}
		else
		{
			for (const auto& entry : std::filesystem::directory_iterator(dir))
				if (entry.is_regular_file())
					headers.insert(entry.path().filename().string());
		}
	}

	inline static const std::map<std::string, Rule> s_rules{
		{ "model",      { {}, false, false, false } },
		{ "file",       { { "model" }, false, false, false } },
		{ "edit",       { { "model" }, false, false, false } },
		{ "simulation", { { "model" }, false, false, false } },
		{ "commands",   { { "model", "file", "edit", "simulation", "render" }, true, false, true } },	// render: page export (T-110); ScriptHost engine (T-202)
		{ "render",     { { "model", "simulation" }, true, false, false } },
		{ "ui",         { { "model", "file", "edit", "simulation", "commands", "render" }, true, true, true } },
	};

	std::filesystem::path m_coreDir;
	std::set<std::string> m_guiHeaders;
	std::set<std::string> m_widgetHeaders;
	std::set<std::string> m_scriptEngineHeaders;
	std::vector<std::string> m_missingDirs;
};

class TST_includeRule : public UnitTest::Test
{
	TEST_CLASS(TST_includeRule)
public:
	TST_includeRule()
		: Test("TST_includeRule")
	{
		ADD_TEST(TST_includeRule::checkerCatchesViolations);
		ADD_TEST(TST_includeRule::coreFollowsIncludeRule);
	}

private:
	// Self-check of the checker on in-memory sources, so a broken checker can't pass the real scan silently.
	TEST_FUNCTION(checkerCatchesViolations)
	{
		TEST_START;

		const IncludeRule rule;
		const std::filesystem::path inc = rule.coreDir() / "inc";
		auto count = [&](const std::string& module, const std::string& content)
		{
			return rule.check(module, inc / module, content).size();
		};

		// Bad includes are caught.
		TEST_COMPARE(count("model", "#include \"file/File.h\"\n"), size_t(1));
		TEST_COMPARE(count("simulation", "  #  include \"commands/Commands.h\"\n"), size_t(1));
		TEST_COMPARE(count("model", "#include <QWidget>\n"), size_t(1));
		TEST_COMPARE(count("commands", "#include <QtWidgets/QPushButton>\n"), size_t(1));
		TEST_COMPARE(count("edit", "#include \"RibbonWidget.h\"\n"), size_t(1));
		TEST_COMPARE(count("file", "#include \"ui/SettingsWidget.h\"\n"), size_t(1));
		TEST_COMPARE(count("model", "#include <QColor>\n"), size_t(1));
		TEST_COMPARE(count("nomodule", ""), size_t(1));

		// Allowed includes pass.
		TEST_COMPARE(count("commands",
			"#include \"model/Model.h\"\n"
			"#include \"simulation/Simulation.h\"\n"
			"#include \"CircuitSimulator_base.h\"\n"
			"#include <QColor>\n"
			"#include <QString>\n"
			"#include <vector>\n"
			"// #include <QWidget>\n"), size_t(0));
		TEST_COMPARE(count("ui", "#include <QWidget>\n#include \"RibbonWidget.h\"\n#include \"commands/Commands.h\"\n"), size_t(0));

		// render uses model, simulation and QtGui only; model and simulation do not include render, commands may (T-110).
		TEST_COMPARE(count("render",
			"#include \"model/Model.h\"\n"
			"#include \"simulation/Simulation.h\"\n"
			"#include <QPainter>\n"
			"#include <QtGui/QImage>\n"), size_t(0));
		TEST_COMPARE(count("render", "#include \"commands/Commands.h\"\n"), size_t(1));
		TEST_COMPARE(count("render", "#include \"file/File.h\"\n"), size_t(1));
		TEST_COMPARE(count("render", "#include <QWidget>\n"), size_t(1));
		TEST_COMPARE(count("model", "#include \"render/Render.h\"\n"), size_t(1));
		TEST_COMPARE(count("simulation", "#include \"render/Render.h\"\n"), size_t(1));
		TEST_COMPARE(count("commands", "#include \"render/Render.h\"\n"), size_t(0));	// page export (T-110)
		TEST_COMPARE(count("commands", "#include \"ui/Ui.h\"\n"), size_t(1));

		// The ScriptHost engine: commands and ui (T-202, D-065 Q12); its widgets: ui only.
		TEST_COMPARE(count("commands", "#include \"ScriptEngine.h\"\n#include \"ScriptMethod.h\"\n#include \"ScriptExtension.h\"\n"), size_t(0));
		TEST_COMPARE(count("ui", "#include \"ScriptEngine.h\"\n#include \"ScriptsWidget.h\"\n"), size_t(0));
		TEST_COMPARE(count("commands", "#include \"ScriptsWidget.h\"\n"), size_t(1));
		TEST_COMPARE(count("commands", "#include \"ScriptHostWidgets.h\"\n"), size_t(1));
		TEST_COMPARE(count("simulation", "#include \"ScriptEngine.h\"\n"), size_t(1));
		TEST_COMPARE(count("model", "#include \"ScriptMethod.h\"\n"), size_t(1));
		TEST_COMPARE(count("render", "#include \"ScriptEngine.h\"\n"), size_t(1));
	}

	TEST_FUNCTION(coreFollowsIncludeRule)
	{
		TEST_START;

		const IncludeRule rule;
		std::string problems;	// all of them in one message; the first TEST_FAIL would end the test
		for (const std::string& dir : rule.missingDirs())
			problems += "\n  header folder not found: " + dir;

		static const std::set<std::string> sourceExtensions{ ".h", ".hpp", ".inl", ".c", ".cpp" };
		size_t scannedFiles = 0;
		for (const char* root : { "inc", "src" })
		{
			for (const auto& entry : std::filesystem::recursive_directory_iterator(rule.coreDir() / root))
			{
				const std::string module = rule.moduleOf(entry.path());
				if (!entry.is_regular_file() || module.empty() || !sourceExtensions.count(entry.path().extension().string()))
					continue;
				++scannedFiles;
				std::ifstream file(entry.path());
				std::stringstream content;
				content << file.rdbuf();
				for (const std::string& violation : rule.check(module, entry.path().parent_path(), content.str()))
					problems += "\n  " + entry.path().lexically_relative(rule.coreDir()).generic_string() + ": " + violation;
			}
		}
		TEST_ASSERT_M(scannedFiles > 0, "no module source files found under " + rule.coreDir().string());
		TEST_ASSERT_M(problems.empty(), "include rule broken:" + problems);
	}
};

TEST_INSTANTIATE(TST_includeRule);
