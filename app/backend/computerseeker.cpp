#include "computerseeker.h"
#include "computermanager.h"
#include <QTimer>

ComputerSeeker::ComputerSeeker(ComputerManager *manager, QString computerName, QObject *parent)
    : QObject(parent), m_ComputerManager(manager), m_ComputerName(computerName),
      m_TimeoutTimer(new QTimer(this))
{
    // If we know this computer, send a WOL packet to wake it up in case it is asleep.
    for (NvComputer * computer: m_ComputerManager->getComputers()) {
        if (this->matchComputer(computer)) {
            computer->wake();
        }
    }

    m_TimeoutTimer->setSingleShot(true);
    connect(m_TimeoutTimer, &QTimer::timeout,
            this, &ComputerSeeker::onTimeout);
    connect(m_ComputerManager, &ComputerManager::computerStateChanged,
            this, &ComputerSeeker::onComputerUpdated);
}

void ComputerSeeker::start(int timeout)
{
    m_TimeoutTimer->start(timeout);
    bool known = false;
    for (NvComputer *computer : m_ComputerManager->getComputers()) {
        if (this->matchComputer(computer)) {
            if (isOnline(computer)) {
                m_TimeoutTimer->stop();
                QTimer::singleShot(0, this, [this, computer] { emit computerFound(computer); });
                return;
            }
            known = true;
            break;
        }
    }
    // Seek desired computer by connecting to it directly when it is not already
    // known (avoiding bogus DNS probes when m_ComputerName is a bound UUID) and
    // by polling it.
    if (!known) {
        m_ComputerManager->addNewHostManually(m_ComputerName);
    }
    m_ComputerManager->startPolling();
}

void ComputerSeeker::onComputerUpdated(NvComputer *computer)
{
    if (!m_TimeoutTimer->isActive()) {
        return;
    }
    if (matchComputer(computer) && isOnline(computer)) {
        m_ComputerManager->stopPollingAsync();
        m_TimeoutTimer->stop();
        emit computerFound(computer);
    }
}

bool ComputerSeeker::matchComputer(NvComputer *computer) const
{
    QString value = m_ComputerName.toLower();

    if (computer->name.toLower() == value || computer->uuid.toLower() == value) {
        return true;
    }

    const NvAddress requested = NvAddress::fromUserInput(m_ComputerName);
    for (const NvAddress& addr : computer->uniqueAddresses()) {
        if (addr.address().compare(requested.address(), Qt::CaseInsensitive) == 0 &&
                addr.port() == requested.port()) {
            return true;
        }
    }

    return false;
}

bool ComputerSeeker::isOnline(NvComputer *computer) const
{
    return computer->state == NvComputer::CS_ONLINE;
}

void ComputerSeeker::onTimeout()
{
    m_TimeoutTimer->stop();
    m_ComputerManager->stopPollingAsync();
    emit errorTimeout();
}
