#include <iostream>
#include <sstream>
#include <set>
#include <vector>
#include <ctime>

#include <unistd.h>
#include <fcntl.h>
#include <sys/poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <string>
#include <stdexcept>
#include <filesystem>

namespace multiwatch
{
    void read_output(int, int, std::string);
}

volatile sig_atomic_t stop_flag = 0;

//* Ctrl+C handler
void handle_sigint(int)
{
    stop_flag = 1;
}

int main(int argc, char *argv[])
{
    if (argc != 2)
    {
        std::cout << "Invalid Number of Arguments !" << std::endl;
        std::cout << "Enter the comma separated commands in double quotes." << std::endl;
        return 1;
    }
    std::cout << argv[1] <<std::endl;

    signal(SIGINT, handle_sigint);

    std::string command = argv[1];

    std::vector<std::string> cmds;
    size_t comma_idx = command.find(",");

    while (comma_idx != std::string::npos)
    {
        cmds.push_back(command.substr(0, comma_idx));
        command = command.substr(comma_idx + 1);
        comma_idx = command.find(",");
    }
    cmds.push_back(command);

    std::vector<struct pollfd> pollfds;
    std::vector<pid_t> pids;
    int completed = 0;

    for (std::string &cmd : cmds)
    {
        std::istringstream iss(cmd);
        std::vector<std::string> token;
        std::string tkn;
        while (iss >> tkn)
        {
            token.push_back(tkn);
        }
        if (token.empty())
            continue;

        pid_t pid = fork();

        if (pid == 0)
        {
            //* Child
            std::vector<char *> args;
            for (auto &str : token)
                args.push_back(str.data());
            args.push_back(nullptr);

            pid_t mypid = getpid();
            std::ostringstream oss;
            oss << ".temp." << mypid << ".txt";
            std::string fname = oss.str();

            int fd = open(fname.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd == -1)
            {
                perror("open");
                exit(1);
            }

            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);

            //* Ignore Ctrl+Z
            signal(SIGTSTP, SIG_IGN);

            execvp(args[0], args.data());
            perror("execvp failed");
            exit(1);
        }
        else
        {
            //* Parent
            pids.push_back(pid);
        }
    }

    std::vector<int> fd(pids.size());
    for (size_t i = 0; i < pids.size(); i++)
    {
        std::ostringstream oss;
        oss << ".temp." << pids[i] << ".txt";
        std::string fname = oss.str();

        while (!std::filesystem::exists(fname))
        {
            usleep(1000);
        }

        fd[i] = open(fname.c_str(), O_RDONLY | O_CREAT);
        if (fd[i] == -1)
        {
            perror("open parent fd");
            continue;
        }

        // Make non-blocking
        int flags = fcntl(fd[i], F_GETFL, 0);
        fcntl(fd[i], F_SETFL, flags | O_NONBLOCK);

        pollfds.push_back({.fd = fd[i], .events = POLLIN, .revents = 0});
    }

    while (completed < (int)pids.size() && !stop_flag)
    {
        int ret = poll(pollfds.data(), pollfds.size(), 100);
        // std::cout << "Completed: " << completed << std::endl;
        if (ret == -1)
        {
            if (errno == EINTR)
                continue;
            perror("poll");
            break;
        }
        else if (ret > 0)
        {
            for (size_t i = 0; i < pollfds.size(); i++)
            {
                short re = pollfds[i].revents;

                if (re & POLLIN)
                {
                    multiwatch::read_output(pollfds[i].fd, i, cmds[i]);
                }

                if (re & POLLHUP)
                {
                    multiwatch::read_output(pollfds[i].fd, i, cmds[i]);
                    close(pollfds[i].fd);
                    pollfds[i].fd = -1;
                    completed++;
                }

                pollfds[i].revents = 0; 
            }
        }

    }

    if (stop_flag)
    {
        for (auto pid : pids)
            kill(pid, SIGKILL);
    }

    for (auto pid : pids)
        waitpid(pid, nullptr, 0);

    // Cleanup temp files
    for (auto pid : pids)
    {
        std::ostringstream oss;
        oss << ".temp." << pid << ".txt";
        std::filesystem::remove(oss.str());
    }

    return 0;
}

void multiwatch::read_output(int fd, int ind, std::string cmd)
{
    char buffer[256];
    ssize_t n;
    std::string output;

    // Read only available bytes
    n = read(fd, buffer, sizeof(buffer));
    if (n > 0)
        output.append(buffer, n);

    if (!output.empty())
    {
        std::time_t now = std::time(nullptr);
        std::tm *local_tm = std::localtime(&now);
        char timebuf[100];
        std::strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", local_tm);

        std::cout << "\"" << cmd << "\", Current time: " << timebuf << std::endl;
        std::cout << "------------------------------------------------" << std::endl;
        std::cout << output;
        if (output.back() != '\n')
            std::cout << "\n";
        std::cout << "------------------------------------------------" << std::endl;
    }
}
