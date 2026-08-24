#include <iostream>
#include <unistd.h>
#include <sstream>
#include <vector>
#include <set>
#include <queue>
#include <format>
#include <cstdlib>
#include <unordered_map>
#include <fstream>

#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>

#define MACHINE_NAME "akuma@user"

#define STATUS_RUN 0
#define STATUS_BG 1
#define STATUS_COMP 2

namespace terminal
{
    class Job;

    std::unordered_map<pid_t, Job *> proccess;
    int currentPidId = 0;
    bool isBlocked = true;
    std::string historyPath;

    void setPath(std::string &path);
    void executeCommand(std::string commamnd, std::string &path, std::deque<std::string>&);
    
    class Job
    {
        std::string command;
        std::set<pid_t> pids;
        int status;
        int pos;
        int fd;
        int id;
        int completed;

    public:
        static int job_count;

        Job(std::string &);
        ~Job();
        void addPid(pid_t);
        void erasePid(pid_t);
        void setFd(int &);
        int getFd();
        void completedPlus();
        bool isCompleted();
        int getId();
        void setStatus(int);
        int getStatus();
        std::string getCommand();
        void killAllProcesses();
        void contAllProcesses();
        void cleanMap();
    };

    int Job::job_count = 0;

    void sigHandler(int);

}

int main()
{
    std::string input;
    std::string path;
    std::string dir_path;
    
    std::deque<std::string> history;
    
    //? History Initialization
    std::ifstream fin(".term_history.txt");

    std::string line;
    while(std::getline(fin,line))
    {
        history.push_back(line);
    }
    fin.close();

    while(history.size() > 1000)
    {
        history.pop_front();
    }
    int history_count = history.size();
    terminal::setPath(path);
    terminal::setPath(dir_path);
    std::ofstream fout(".term_history.txt",std::ios::app);

    signal(SIGINT, terminal::sigHandler);
    signal(SIGTSTP, terminal::sigHandler);

    do
    {
        std::cout << MACHINE_NAME << ":" << path << "$";
        std::getline(std::cin, input);
        std::cout << input << std::endl;
    
        // if(input
        history.push_back(input);
        terminal::executeCommand(input, path, history);

        terminal::historyPath = dir_path + "/.term_history.txt";
        fout << input << std::endl;
        fout.close();
        do
        {
            int status;
            errno = 0; 
            pid_t result_pid = waitpid(-1, &status, WNOHANG);

            if (result_pid == 0)
            {
                //* Children is Running
                //todo Undo this if it breaks
                if(terminal::currentPidId != 0)
                {
                    terminal::Job *job = terminal::proccess[terminal::currentPidId];
                    if (job->getStatus() == STATUS_RUN)
                    {
                        int fd = job->getFd();
                        ssize_t n;
                        char buffer[256];
                        std::string output;
                        while ((n = read(fd, buffer, sizeof(buffer))) > 0)
                        {
                            output.append(buffer, n);
                        }
                        if(!output.empty())
                        std::cout << output << std::endl;
                    }
                }
            }
            else if (result_pid > 0)
            {
                //* Completion
                terminal::Job *job = terminal::proccess[result_pid];

                int fd = job->getFd();
                job->completedPlus();
                if (job->isCompleted())
                {
                    if (job->getStatus() == STATUS_BG)
                    {
                        std::cout << "[" << job->getId() << "]+ Done " << job->getCommand() << std::endl;
                    }
                    ssize_t n;
                    char buffer[256];
                    std::string output;
                    // close(pipefds[pipefds.size() - 1]);
                    while ((n = read(fd, buffer, sizeof(buffer))) > 0)
                    {
                        output.append(buffer, n);
                    }
                    close(fd);
                    bool flag = true;
                    if (job->getStatus() == STATUS_BG)
                        flag = false;
                    job->cleanMap();
                    delete job;

                    std::cout << output << std::endl;
                    terminal::proccess.erase(result_pid);
                    if (flag)
                        break;
                }
            }
            else
            { // result == -1
                if (errno == ECHILD)
                {
                    break;
                }
                else
                {
                    throw std::runtime_error("Error occured while while executing waitpid !!");
                    break;
                }
            }
            usleep(10000);
        } while (terminal::isBlocked != false);

    } while (input != "exit");

    //? History Saving
    // std::ofstream fout(".term_history.txt",std::ios::app);
    // for (int i = 0; i < history_count; i++)
    // {
    //     history.pop_front();
    // }
    // while(!history.empty())
    // {
    //     fout << history.front() << std::endl;
    //     history.pop_front();
    // }
    // fout.close();

    return 0;
}

void terminal::setPath(std::string &path)
{
    char *cwd = getcwd(NULL, 0);

    if (cwd != NULL)
        path = std::string(cwd);
    else
        std::cout << "Failed Path" << std::endl;
}

void terminal::executeCommand(std::string command, std::string &path, std::deque<std::string>& history)
{

    terminal::Job *job = new Job(command);
    terminal::isBlocked = true;

    std::vector<std::string> cmds;
    int pipe_idx = command.find("|");

    // todo Dividing commads w.r.t. different pipes
    while (pipe_idx != -1)
    {
        cmds.push_back(command.substr(0, pipe_idx));
        command = command.substr(pipe_idx + 1, command.length());
        pipe_idx = command.find("|");
    }
    cmds.push_back(command);

    int num_pipe = cmds.size() - 1;
    std::vector<int> pipefds;

    
    pid_t pid;
    for (int cmd_idx = 0; cmd_idx < cmds.size(); cmd_idx++)
    {
        int pipefd[2];
        // if(num_pipe != 0)
        // {
        pipe(pipefd);
        pipefds.push_back(pipefd[0]);
        pipefds.push_back(pipefd[1]);
        // }
        // * Getting the tokens
        std::istringstream iss(cmds[cmd_idx]);
        std::vector<std::string> token;
        std::string tkn;
        while (iss >> tkn)
        {
            token.push_back(tkn);
            if(tkn == "multiWatch")
            {
                token.pop_back();
                token.push_back("./multiwatch");
                std::string new_tkn = "";
                while(iss >> tkn)
                {
                    new_tkn += tkn;
                    new_tkn += " ";
                }
                new_tkn.pop_back();
                token.push_back(new_tkn);
            }
        }

        if (token.empty())
        {
            terminal::currentPidId = 0;
            terminal::isBlocked = false;
            return;
        }
        if (token[0] == "exit")
        {
            terminal::currentPidId = 0;
            terminal::isBlocked = false;
            return;
        }

        if (token[0] == "block")
        {
            terminal::currentPidId = 0;
            terminal::isBlocked = true;
            return;
        }

        if (token[0] == "cd")
        {
            if (std::string(token[0]) == "cd")
            {
                std::string cwd = (token.size() > 1) ? token[1] : getenv("HOME");
                if (chdir(cwd.c_str()) == 0)
                {
                    path = std::string(cwd);
                    setPath(path);
                }
                else
                {
                    std::cout << "cd failed !! Invalid Path" << std::endl;
                }
                // todo May need to change it to continue
                // return "";
                continue;
            }
        }

        pid = fork();

        if (pid == 0)
        {
            //* Child Command Process
            std::vector<char *> args;

            bool inRedirection, outRedirection;
            inRedirection = outRedirection = false;
            int inFd = -1, outFd = -1;

            std::vector<std::string>::iterator tkn_ite = token.begin();

            while (tkn_ite != token.end())
            {
                std::string &str = *tkn_ite;
                if (str == ">")
                {
                    outRedirection = true;
                    tkn_ite++;
                    continue;
                }
                else if (str == "<")
                {
                    inRedirection = true;
                    tkn_ite++;
                    continue;
                }

                if (inRedirection)
                {
                    inRedirection = false;
                    inFd = open(str.c_str(), O_RDONLY);
                    if (inFd < 0)
                    {
                        std::cout << "Error While Opening File" << std::endl;
                    }
                    tkn_ite++;
                    continue;
                }
                else if (outRedirection)
                {
                    outRedirection = false;
                    outFd = open(str.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
                    if (outFd < 0)
                    {
                        std::cout << "Error While Opening the File" << std::endl;
                    }
                    tkn_ite++;
                    continue;
                }

                args.push_back(&str[0]);
                tkn_ite++;
            }

            args.push_back(nullptr);

            // todo Update the conditions for pipe
            if (outFd == -1)
            {
                dup2(pipefds[pipefds.size() - 1], STDOUT_FILENO);
            }
            else
            {
                dup2(outFd, STDOUT_FILENO);
                dup2(outFd, STDERR_FILENO);
                //     // dup2(pipefd[1], STDERR_FILENO);
            }

            if (inFd != -1)
                dup2(inFd, STDIN_FILENO);
            else if (cmd_idx != 0)
                dup2(pipefds[pipefds.size() - 4], STDIN_FILENO);

            for (int pipe_fd : pipefds)
            {
                close(pipe_fd);
            }
            if (inFd != -1)
                close(inFd);
            if (outFd != -1)
                close(outFd);
            
            // todo ignore the CTRL+Z
            signal(SIGTSTP, SIG_IGN);

            
            if(token[0] == "history")
            {
                std::cout << "Inside the if loop" << std::endl;
                int offset;
                if(history.size() < 1000)
                {
                    offset = history.size();
                }
                else{
                    offset = 1000;
                }

                for (std::deque<std::string>::iterator ite = history.end()-offset; ite != history.end(); ite++)
                {
                    std::cout << *ite << std::endl;
                }

                _exit(0);
            }
            else
            {
                execvp(args[0], args.data());
                throw std::runtime_error("Execute Command Failed !!");
            }

        }
        else
        {
            //* Parent Tab Process
            job->addPid(pid);
            terminal::proccess[pid] = job;
            
            
        }
    }

   
    // todo Parent Handling of the childs
    terminal::currentPidId = pid;
    for (int fd = 0; fd < pipefds.size() - 2; fd++)
    {
        close(pipefds[fd]);
    }
   
    close(pipefds[pipefds.size() - 1]);
    
    //* 0 block until child completes the execution
   
    int flags = fcntl(pipefds[pipefds.size() - 2], F_GETFL, 0);
    fcntl(pipefds[pipefds.size() - 2], F_SETFL, flags | O_NONBLOCK);
    job->setFd(pipefds[pipefds.size() - 2]);
}

void terminal::sigHandler(int sig)
{
    if (sig == SIGINT)
    {
       
        terminal::Job *job = terminal::proccess[currentPidId];
        job->killAllProcesses();
        terminal::currentPidId = 0;
        terminal::isBlocked = false;
    }
    else if (sig == SIGTSTP)
    {
       
        terminal::Job *job = terminal::proccess[currentPidId];
        std::cout << "[" << job->getId() << "] BG" << job->getCommand() << std::endl;
        job->setStatus(STATUS_BG);

       
        terminal::currentPidId = 0;
        terminal::isBlocked = false;
    }
}

terminal::Job::Job(std::string &command_arg)
{
    command = command_arg;
    id = ++terminal::Job::job_count;
    fd = -1;
    completed = 0;
    status = STATUS_RUN;
    
}

terminal::Job::~Job()
{
    close(fd);

}

void terminal::Job::addPid(pid_t pid)
{
    pids.insert(pid);
}

void terminal::Job::erasePid(pid_t pid)
{
    pids.erase(pid);
}

void terminal::Job::setFd(int &fd_arg)
{
    fd = fd_arg;
}

int terminal::Job::getFd()
{
    return fd;
}

void terminal::Job::completedPlus()
{
    ++completed;
}

bool terminal::Job::isCompleted()
{
    if (completed == pids.size())
        return true;
    else
        return false;
}

int terminal::Job::getId()
{
    return id;
}

void terminal::Job::setStatus(int sts)
{
    status = sts;
}

int terminal::Job::getStatus()
{
    return status;
}

std::string terminal::Job::getCommand()
{
    return command;
}

void terminal::Job::killAllProcesses()
{
    for (pid_t pid : pids)
    {
        kill(pid, SIGKILL);
        std::cout << "Killed Process with pid: " << pid << std::endl;
    }
}

void terminal::Job::contAllProcesses()
{
    for (pid_t pid : pids)
    {
        kill(pid, SIGCONT);
    }
}

void terminal::Job::cleanMap()
{
    for (pid_t pid : pids)
    {
        terminal::proccess.erase(pid);
    }
}
