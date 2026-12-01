#include "util/Sandbox.h"
#include "util/Tmux.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

using rega::runTmux;
using rega::tmuxCommandAllowed;

namespace
{

// The NoNewPrivs line of /proc/self/status: "1" once denyNetwork() ran.
std::string noNewPrivs()
{
	std::ifstream in("/proc/self/status");
	std::string line;
	while(std::getline(in, line))
	{
		if(line.starts_with("NoNewPrivs:"))
		{
			return line.substr(line.find_last_of(" \t") + 1);
		}
	}
	return "";
}

// A `tmux` first on PATH: display prints whether it runs with no new
// privileges (what stops a tmux AppImage mounting itself; 0 without /proc),
// load-buffer echoes its stdin, select-pane fails.
class FakeTmux : public testing::Test
{
protected:
	static void SetUpTestSuite()
	{
		const auto dir =
		    std::filesystem::path(testing::TempDir()) / "rega-fake-tmux";
		std::filesystem::create_directories(dir);
		const auto tmux = dir / "tmux";
		std::ofstream(tmux)
		    << "#!/bin/sh\n"
		       "case \"$1\" in\n"
		       "display) [ -r /proc/self/status ] || { echo 0; exit; }\n"
		       "  sed -n 's/^NoNewPrivs:[[:space:]]*//p' /proc/self/status ;;\n"
		       "load-buffer) cat ;;\n"
		       "*) echo \"no pane\" >&2; exit 1 ;;\n"
		       "esac\n";
		std::filesystem::permissions(tmux, std::filesystem::perms::owner_all);
		const char* path = std::getenv("PATH");
		setenv("PATH",
		       (dir.string() + ":" + (path ? path : "/usr/bin:/bin")).c_str(),
		       1);
		setenv("TMUX", "/tmp/fake,1,0", 1);
	}
};

} // namespace

TEST(Tmux, AllowsTheCommandsRegaRuns)
{
	EXPECT_TRUE(tmuxCommandAllowed({"display", "-p", "#{client_termname}"}));
	EXPECT_TRUE(tmuxCommandAllowed(
	    {"display", "-p", "#{client_cell_width} #{client_cell_height}"}));
	EXPECT_TRUE(tmuxCommandAllowed({"show", "-Apv", "allow-passthrough"}));
	EXPECT_TRUE(tmuxCommandAllowed({"show-environment", "LC_TERMINAL"}));
	EXPECT_TRUE(tmuxCommandAllowed(
	    {"list-clients", "-F", "#{client_pid}", "-t", "$12"}));
	EXPECT_TRUE(tmuxCommandAllowed({"load-buffer", "-w", "-"}));
	EXPECT_TRUE(tmuxCommandAllowed({"select-pane", "-L"}));
}

TEST(Tmux, RefusesWhatCouldRunACommand)
{
	// #() in a format runs a shell command; so do run-shell and friends.
	EXPECT_FALSE(tmuxCommandAllowed({"display", "-p", "#(id)"}));
	EXPECT_FALSE(tmuxCommandAllowed({"run-shell", "id"}));
	EXPECT_FALSE(tmuxCommandAllowed({"show", "-Apv", "default-command"}));
	EXPECT_FALSE(tmuxCommandAllowed(
	    {"list-clients", "-F", "#{client_pid}", "-t", "$(id)"}));
	EXPECT_FALSE(tmuxCommandAllowed({"load-buffer", "/etc/passwd"}));
	EXPECT_FALSE(tmuxCommandAllowed({"select-pane", "-t", "x"}));
	EXPECT_FALSE(tmuxCommandAllowed({}));

	const rega::TmuxResult r = runTmux({"display", "-p", "#(id)"});
	EXPECT_FALSE(r.m_ok);
	EXPECT_NE(r.m_err.find("refused"), std::string::npos) << r.m_err;
}

TEST_F(FakeTmux, ReadsOutputFeedsInputReportsFailure)
{
	const rega::TmuxResult version = runTmux({"display", "-p", "#{version}"});
	EXPECT_TRUE(version.m_ok) << version.m_err;
	EXPECT_FALSE(version.m_out.empty());

	// More than a pipe holds: written while tmux reads.
	const std::string text(1 << 20, 'x');
	const rega::TmuxResult copied = runTmux({"load-buffer", "-"}, text);
	EXPECT_TRUE(copied.m_ok) << copied.m_err;
	EXPECT_EQ(copied.m_out.size(), text.size());

	const rega::TmuxResult move = runTmux({"select-pane", "-L"});
	EXPECT_FALSE(move.m_ok);
	EXPECT_EQ(move.m_err, "no pane");
}

#ifdef __linux__
// The bug: under the sandbox a tmux AppImage couldn't start, so rega saw no
// passthrough, no client, no version. The helper keeps tmux outside it.
TEST_F(FakeTmux, HelperRunsTmuxOutsideTheSandbox)
{
	if(noNewPrivs() != "0")
	{
		GTEST_SKIP() << "this test process is sandboxed already";
	}
	ASSERT_TRUE(rega::startTmuxBroker());
	if(!rega::denyNetwork())
	{
		GTEST_SKIP() << "no seccomp here";
	}
	EXPECT_EQ(noNewPrivs(), "1");
	const rega::TmuxResult r = runTmux({"display", "-p", "#{version}"});
	EXPECT_TRUE(r.m_ok) << r.m_err;
	EXPECT_EQ(r.m_out, "0");
	const rega::TmuxResult copied = runTmux({"load-buffer", "-"}, "hello");
	EXPECT_EQ(copied.m_out, "hello");
}
#endif
