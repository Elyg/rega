#include "util/Tmux.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace rega
{

namespace
{

// Every format rega asks tmux for. A format is a program: #() in one runs a
// shell command, so the helper outside the sandbox takes none but these.
constexpr std::string_view FORMATS[] = {
    "#{client_termname}",
    "#{version}",
    "#{client_cell_width} #{client_cell_height}",
    "#{client_termfeatures}",
    "#{set-clipboard}",
    "#{session_id}",
};
constexpr std::string_view OPTIONS[] = {"allow-passthrough",
                                        "update-environment"};
constexpr std::string_view PANE_MOVES[] = {"-L", "-R", "-U", "-D"};

template <typename List>
bool oneOf(std::string_view s, const List& list)
{
	return std::find(std::begin(list), std::end(list), s) != std::end(list);
}

// "$3": what #{session_id} prints.
bool sessionId(std::string_view s)
{
	return s.size() >= 2 && s.front() == '$' &&
	       std::all_of(s.begin() + 1,
	                   s.end(),
	                   [](char c)
	                   {
		                   return std::isdigit(static_cast<unsigned char>(c)) !=
		                          0;
	                   });
}

} // namespace

bool tmuxCommandAllowed(const std::vector<std::string>& a)
{
	if(a.empty())
	{
		return false;
	}
	const std::string_view cmd = a[0];
	if(cmd == "display")
	{
		return a.size() == 3 && a[1] == "-p" && oneOf(a[2], FORMATS);
	}
	if(cmd == "show")
	{
		return a.size() == 3 && a[1] == "-Apv" && oneOf(a[2], OPTIONS);
	}
	if(cmd == "show-environment")
	{
		return a.size() == 2 && a[1] == "LC_TERMINAL";
	}
	if(cmd == "list-clients")
	{
		return a.size() == 5 && a[1] == "-F" && a[2] == "#{client_pid}" &&
		       a[3] == "-t" && sessionId(a[4]);
	}
	if(cmd == "load-buffer")
	{
		return (a.size() == 2 && a[1] == "-") ||
		       (a.size() == 3 && a[1] == "-w" && a[2] == "-");
	}
	if(cmd == "select-pane")
	{
		return a.size() == 2 && oneOf(a[1], PANE_MOVES);
	}
	return false;
}

} // namespace rega

#ifdef _WIN32

namespace rega
{

TmuxResult runTmux(const std::vector<std::string>&, std::string_view)
{
	return {false, "", "no tmux on Windows"};
}

bool startTmuxBroker()
{
	return true;
}

} // namespace rega

#else

#include <sys/wait.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <unistd.h>

// Only where denyNetwork() installs a sandbox is a helper outside it needed.
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
#define REGA_TMUX_BROKER 1
#include <sys/prctl.h>
#include <sys/socket.h>
#endif

extern char** environ;

namespace rega
{

namespace
{

std::string trimmed(std::string s)
{
	while(!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
	{
		s.pop_back();
	}
	return s;
}

bool closeOnExecPipe(int fds[2])
{
	if(pipe(fds) != 0)
	{
		return false;
	}
	fcntl(fds[0], F_SETFD, FD_CLOEXEC);
	fcntl(fds[1], F_SETFD, FD_CLOEXEC);
	return true;
}

void closeFd(int& fd)
{
	if(fd >= 0)
	{
		close(fd);
		fd = -1;
	}
}

// write() to a pipe tmux closed early raises SIGPIPE, which would end rega:
// held back on this thread meanwhile, and dropped if it came.
class NoSigpipe
{
public:
	NoSigpipe()
	{
		sigemptyset(&m_pipe);
		sigaddset(&m_pipe, SIGPIPE);
		pthread_sigmask(SIG_BLOCK, &m_pipe, &m_old);
	}
	~NoSigpipe()
	{
		sigset_t pending;
		sigpending(&pending);
		if(sigismember(&pending, SIGPIPE) && !sigismember(&m_old, SIGPIPE))
		{
			int sig = 0;
			sigwait(&m_pipe, &sig);
		}
		pthread_sigmask(SIG_SETMASK, &m_old, nullptr);
	}
	NoSigpipe(const NoSigpipe&) = delete;
	NoSigpipe& operator=(const NoSigpipe&) = delete;

private:
	sigset_t m_pipe{}, m_old{};
};

// Run tmux here: no shell, stdout and stderr read back. load-buffer reads
// `input` on stdin; other commands keep rega's (tmux finds the pane by it).
TmuxResult spawnTmux(const std::vector<std::string>& args,
                     std::string_view input)
{
	TmuxResult r;
	const bool feed = args.front() == "load-buffer";
	int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
	if((feed && !closeOnExecPipe(in)) || !closeOnExecPipe(out) ||
	   !closeOnExecPipe(err))
	{
		r.m_err = std::string("pipe: ") + std::strerror(errno);
		for(int* fd : {&in[0], &in[1], &out[0], &out[1], &err[0], &err[1]})
		{
			closeFd(*fd);
		}
		return r;
	}
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init(&fa);
	if(feed)
	{
		posix_spawn_file_actions_adddup2(&fa, in[0], 0);
	}
	posix_spawn_file_actions_adddup2(&fa, out[1], 1);
	posix_spawn_file_actions_adddup2(&fa, err[1], 2);
	// The helper ignores what the terminal sends its process group.
	posix_spawnattr_t attr;
	posix_spawnattr_init(&attr);
	sigset_t defaults;
	sigemptyset(&defaults);
	sigaddset(&defaults, SIGINT);
	sigaddset(&defaults, SIGQUIT);
	sigaddset(&defaults, SIGPIPE);
	posix_spawnattr_setsigdefault(&attr, &defaults);
	posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGDEF);

	std::vector<char*> argv;
	argv.push_back(const_cast<char*>("tmux"));
	for(const std::string& a : args)
	{
		argv.push_back(const_cast<char*>(a.c_str()));
	}
	argv.push_back(nullptr);
	pid_t pid = -1;
	const int spawned =
	    posix_spawnp(&pid, "tmux", &fa, &attr, argv.data(), environ);
	posix_spawn_file_actions_destroy(&fa);
	posix_spawnattr_destroy(&attr);
	closeFd(in[0]);
	closeFd(out[1]);
	closeFd(err[1]);
	if(spawned != 0)
	{
		closeFd(in[1]);
		closeFd(out[0]);
		closeFd(err[0]);
		r.m_err = std::string("tmux: ") + std::strerror(spawned);
		return r;
	}

	NoSigpipe noSigpipe;
	if(in[1] >= 0)
	{
		fcntl(in[1], F_SETFL, O_NONBLOCK);
		if(input.empty())
		{
			closeFd(in[1]);
		}
	}
	size_t written = 0;
	while(in[1] >= 0 || out[0] >= 0 || err[0] >= 0)
	{
		pollfd fds[3];
		int n = 0;
		for(int fd : {in[1], out[0], err[0]})
		{
			if(fd >= 0)
			{
				fds[n++] = {fd, short(fd == in[1] ? POLLOUT : POLLIN), 0};
			}
		}
		if(poll(fds, nfds_t(n), -1) < 0)
		{
			if(errno == EINTR)
			{
				continue;
			}
			break;
		}
		for(int i = 0; i < n; ++i)
		{
			if(fds[i].revents == 0)
			{
				continue;
			}
			if(fds[i].fd == in[1])
			{
				const ssize_t w = write(in[1],
				                        input.data() + written,
				                        input.size() - written);
				if(w > 0)
				{
					written += size_t(w);
				}
				if(written == input.size() ||
				   (w < 0 && errno != EAGAIN && errno != EINTR))
				{
					closeFd(in[1]);
				}
				continue;
			}
			int& fd = fds[i].fd == out[0] ? out[0] : err[0];
			std::string& to = &fd == &out[0] ? r.m_out : r.m_err;
			char buf[4096];
			const ssize_t got = read(fd, buf, sizeof buf);
			if(got > 0)
			{
				to.append(buf, size_t(got));
			}
			else if(got == 0 || (errno != EINTR && errno != EAGAIN))
			{
				closeFd(fd);
			}
		}
	}
	closeFd(in[1]);
	closeFd(out[0]);
	closeFd(err[0]);
	int status = 0;
	while(waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
	r.m_ok = WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
	         written == input.size();
	r.m_out = trimmed(std::move(r.m_out));
	r.m_err = trimmed(std::move(r.m_err));
	return r;
}

#ifdef REGA_TMUX_BROKER

// Requests and replies, both ways: lengths (u32) then bytes.
constexpr uint32_t MAX_ARGS = 8;
constexpr uint32_t MAX_ARG = 256;
constexpr uint32_t MAX_TEXT = 64u << 20; // a copied text, a reply

std::mutex BROKER_MUTEX;
int BROKER_FD = -1; ///< rega's end of the helper's socket; -1: none

bool sendAll(int fd, const void* data, size_t n)
{
	const char* p = static_cast<const char*>(data);
	while(n > 0)
	{
		const ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
		if(w < 0 && errno == EINTR)
		{
			continue;
		}
		if(w <= 0)
		{
			return false;
		}
		p += w;
		n -= size_t(w);
	}
	return true;
}

bool recvAll(int fd, void* data, size_t n)
{
	char* p = static_cast<char*>(data);
	while(n > 0)
	{
		const ssize_t got = recv(fd, p, n, 0);
		if(got < 0 && errno == EINTR)
		{
			continue;
		}
		if(got <= 0)
		{
			return false;
		}
		p += got;
		n -= size_t(got);
	}
	return true;
}

bool sendU32(int fd, uint32_t v)
{
	return sendAll(fd, &v, sizeof v);
}

bool recvU32(int fd, uint32_t& v)
{
	return recvAll(fd, &v, sizeof v);
}

bool sendText(int fd, std::string_view s)
{
	return s.size() <= MAX_TEXT && sendU32(fd, uint32_t(s.size())) &&
	       sendAll(fd, s.data(), s.size());
}

bool recvText(int fd, std::string& s, uint32_t max)
{
	uint32_t n = 0;
	if(!recvU32(fd, n) || n > max)
	{
		return false;
	}
	s.resize(n);
	return recvAll(fd, s.data(), n);
}

// The helper: serve requests until rega closes its end (or exits).
[[noreturn]] void serve(int fd)
{
	for(;;)
	{
		uint32_t argc = 0;
		if(!recvU32(fd, argc) || argc == 0 || argc > MAX_ARGS)
		{
			_exit(0);
		}
		std::vector<std::string> args(argc);
		for(std::string& a : args)
		{
			if(!recvText(fd, a, MAX_ARG))
			{
				_exit(0);
			}
		}
		std::string input;
		if(!recvText(fd, input, MAX_TEXT))
		{
			_exit(0);
		}
		const TmuxResult r =
		    tmuxCommandAllowed(args)
		        ? spawnTmux(args, input)
		        : TmuxResult{false, "", "refused: tmux " + args[0]};
		if(!sendU32(fd, r.m_ok ? 1 : 0) || !sendText(fd, r.m_out) ||
		   !sendText(fd, r.m_err))
		{
			_exit(0);
		}
	}
}

// One request to the helper; false if it is gone.
bool ask(int fd,
         const std::vector<std::string>& args,
         std::string_view input,
         TmuxResult& r)
{
	if(!sendU32(fd, uint32_t(args.size())))
	{
		return false;
	}
	for(const std::string& a : args)
	{
		if(!sendText(fd, a))
		{
			return false;
		}
	}
	uint32_t ok = 0;
	if(!sendText(fd, input) || !recvU32(fd, ok) ||
	   !recvText(fd, r.m_out, MAX_TEXT) || !recvText(fd, r.m_err, MAX_TEXT))
	{
		return false;
	}
	r.m_ok = ok == 1;
	return true;
}

#endif

} // namespace

TmuxResult runTmux(const std::vector<std::string>& args, std::string_view input)
{
	if(!tmuxCommandAllowed(args))
	{
		return {false, "", "refused: not a command rega runs"};
	}
#ifdef REGA_TMUX_BROKER
	{
		const std::lock_guard lock(BROKER_MUTEX);
		if(BROKER_FD >= 0)
		{
			TmuxResult r;
			if(ask(BROKER_FD, args, input, r))
			{
				return r;
			}
			// Gone (killed?): from here tmux runs from rega itself.
			closeFd(BROKER_FD);
		}
	}
#endif
	return spawnTmux(args, input);
}

bool startTmuxBroker()
{
#ifdef REGA_TMUX_BROKER
	const char* tmux = std::getenv("TMUX");
	if(!tmux || !*tmux || BROKER_FD >= 0)
	{
		return true;
	}
	int sv[2];
	if(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0)
	{
		return false;
	}
	const pid_t pid = fork();
	if(pid < 0)
	{
		close(sv[0]);
		close(sv[1]);
		return false;
	}
	if(pid == 0)
	{
		close(sv[0]);
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		prctl(PR_SET_NAME, "rega-tmux");
		// Ctrl-C reaches the whole process group; rega decides about it.
		signal(SIGINT, SIG_IGN);
		signal(SIGQUIT, SIG_IGN);
		serve(sv[1]);
	}
	close(sv[1]);
	BROKER_FD = sv[0];
#endif
	return true;
}

} // namespace rega

#endif
