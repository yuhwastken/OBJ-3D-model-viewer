#include <QApplication>
#include <QMainWindow>
#include <QWidget>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QComboBox>
#include <QSlider>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QRadioButton>
#include <QButtonGroup>
#include <QScrollArea>
#include <QLabel>
#include <QMessageBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <QSurfaceFormat>

#include <QVTKOpenGLNativeWidget.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkSmartPointer.h>
#include <vtkAxesActor.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkOBJReader.h>
#include <vtkPNGReader.h>
#include <vtkTexture.h>
#include <vtkPlane.h>
#include <vtkClipPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkActor.h>
#include <vtkRenderer.h>
#include <vtkInteractorStyleTrackballCamera.h>

#include "serial_input/serialib.h"

#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>

#define PI 3.1415926535

struct TransRot {
    float roll = 0;
    float pitch = 0;
    float yaw = 0;
    float tof = 0;
};

struct SceneObject {
    QString fileName;
    vtkSmartPointer<vtkOBJReader> objReader;
    vtkSmartPointer<vtkPNGReader> pngReader;
    vtkSmartPointer<vtkTexture> texture;
    vtkSmartPointer<vtkClipPolyData> clipper;
    vtkSmartPointer<vtkPolyDataMapper> mapper;
    vtkSmartPointer<vtkActor> actor;
    bool isClipped = true;
    bool showWhenUnclipped = true;
};

bool String_To_TransRot(const char st[], TransRot &transrot) {
    int i = 0;
    int acc_idx = 0;
    float acc[4] = {0, 0, 0, 0};
    int temp_idx = 0;
    char temp[32];

    while (st[i] != '\0' && st[i] != '\n' && st[i] != '\r') {
        if (st[i] == ',') {
            temp[temp_idx] = '\0';
            if (acc_idx < 4) {
                acc[acc_idx++] = std::atof(temp);
            }
            temp_idx = 0;
        } else {
            if (temp_idx < 31) {
                temp[temp_idx++] = st[i];
            }
        }
        i++;
    }

    if (temp_idx > 0 && acc_idx < 4) {
        temp[temp_idx] = '\0';
        acc[acc_idx++] = std::atof(temp);
    }

    if (acc_idx == 4) {
        transrot.roll = acc[0] * PI / 180.0f;
        transrot.pitch = acc[1] * PI / 180.0f;
        transrot.yaw = acc[2] * PI / 180.0f;
        transrot.tof = (acc[3] > 600 || acc[3] == -1) ? 0 : acc[3];
        return true;
    }
    return false;
}

class SlicerMainWindow : public QMainWindow {
public:
    SlicerMainWindow(QWidget *parent = nullptr) : QMainWindow(parent) {
        setWindowTitle("3D Model Cross-Section Slicer");
        resize(1360, 820);

        auto *centralWidget = new QWidget(this);
        auto *mainLayout = new QHBoxLayout(centralWidget);
        mainLayout->setContentsMargins(6, 6, 6, 6);

        // VTK section
        vtkWidget = new QVTKOpenGLNativeWidget(this);
        mainLayout->addWidget(vtkWidget, /*stretch=*/4);

        // sidebar section to control params
        auto *controlPanel = new QWidget(this);
        controlPanel->setMinimumWidth(330);
        auto *panelLayout = new QVBoxLayout(controlPanel);
        panelLayout->setAlignment(Qt::AlignTop);

        // serial port control
        auto *serialGroup = new QGroupBox("Serial Connection",this);
        auto *serialLayout = new QVBoxLayout(serialGroup);

        auto *portRow = new QHBoxLayout();
        portCombo = new QComboBox(this);
        auto *refreshPortsBtn = new QPushButton("Refresh",this);
        refreshPortsBtn->setFixedWidth(70);
        portRow->addWidget(portCombo);
        portRow->addWidget(refreshPortsBtn);

        connectBtn = new QPushButton("Connect",this);
        statusLabel = new QLabel("Disconnected",this);

        serialLayout->addLayout(portRow);
        serialLayout->addWidget(connectBtn);
        serialLayout->addWidget(statusLabel);
        panelLayout->addWidget(serialGroup);

        // clipping plane and height offset
        auto *planeGroup = new QGroupBox("Clipping Plane Controls", this);
        auto *planeLayout = new QVBoxLayout(planeGroup);

        auto *offsetHeader = new QHBoxLayout();
        offsetHeader->addWidget(new QLabel("Height Offset:", this));
        offsetSpin = new QDoubleSpinBox(this);
        offsetSpin->setRange(-25.0, 25.0);
        offsetSpin->setSingleStep(0.05);
        offsetSpin->setDecimals(2);
        offsetSpin->setValue(offset);
        offsetHeader->addWidget(offsetSpin);

        offsetSlider = new QSlider(Qt::Horizontal, this);
        offsetSlider->setRange(-500, 500);
        offsetSlider->setValue(static_cast<int>(offset * 20.0f));

        auto *resetBtn = new QPushButton("Reset Clipping Plane", this);
        auto *calibrateBtn = new QPushButton("Zero Height at Current", this);

        planeLayout->addLayout(offsetHeader);
        planeLayout->addWidget(offsetSlider);
        planeLayout->addWidget(resetBtn);
        planeLayout->addWidget(calibrateBtn);
        panelLayout->addWidget(planeGroup);

        // import multiple objects, .obj file must has same name with .png
        auto *objectsGroup = new QGroupBox("3D Objects (OBJ + matching PNG)",this);
        auto *objectsLayout = new QVBoxLayout(objectsGroup);

        auto *importRow = new QHBoxLayout();
        auto *importMultiBtn = new QPushButton("Import .OBJ Models...",this);
        auto *clearAllBtn = new QPushButton("Clear All",this);
        clearAllBtn->setFixedWidth(75);
        importRow->addWidget(importMultiBtn);
        importRow->addWidget(clearAllBtn);
        objectsLayout->addLayout(importRow);

        auto *scrollArea = new QScrollArea(this);
        scrollArea->setWidgetResizable(true);
        objectListContainer = new QWidget(this);
        objectListLayout = new QVBoxLayout(objectListContainer);
        objectListLayout->setAlignment(Qt::AlignTop);
        scrollArea->setWidget(objectListContainer);

        objectsLayout->addWidget(scrollArea);
        panelLayout->addWidget(objectsGroup, /*stretch=*/1);

        mainLayout->addWidget(controlPanel, /*stretch=*/1);
        setCentralWidget(centralWidget);

        // vtk section init
        renderWindow = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
        vtkWidget->setRenderWindow(renderWindow);

        plane = vtkSmartPointer<vtkPlane>::New();
        plane->SetOrigin(0.0,0.0,0.0);
        plane->SetNormal(0.0,-1.0,0.0);

        renderer = vtkSmartPointer<vtkRenderer>::New();
        renderer->SetBackground(0.1,0.1,0.1);
        renderWindow->AddRenderer(renderer);

        auto style = vtkSmartPointer<vtkInteractorStyleTrackballCamera>::New();
        vtkWidget->interactor()->SetInteractorStyle(style);

        auto axes = vtkSmartPointer<vtkAxesActor>::New();
        axes->SetTotalLength(1.0,1.0,1.0);

        axesWidget = vtkSmartPointer<vtkOrientationMarkerWidget>::New();
        axesWidget->SetOrientationMarker(axes);
        axesWidget->SetInteractor(vtkWidget->interactor());
        axesWidget->SetViewport(0.0,0.0,0.15,0.15);
        axesWidget->SetEnabled(1);
        axesWidget->InteractiveOff();


        // serial port connect
        refreshSerialPorts();
        // function connect is QObject::connect maybe

        // gọi hàm refreshSerialPorts()
        connect(refreshPortsBtn, &QPushButton::clicked, this, &SlicerMainWindow::refreshSerialPorts);

        // nút xác nhận kết nối với cổng được chọn
        connect(connectBtn, &QPushButton::clicked, this, [this]() {
            if (serial.isDeviceOpen()) {
                serial.closeDevice();
                connectBtn->setText("Connect");
                statusLabel->setText("Disconnected");
                return;
            }

            QString portName = portCombo->currentData().toString();
            if (portName.isEmpty()) {
                statusLabel->setText("No port selected");
                return;
            }

            char errorOpening = serial.openDevice(portName.toUtf8().constData(), 115200);
            if (errorOpening == 1) {
                serial.flushReceiver();
                connectBtn->setText("Disconnect");
                statusLabel->setText(QString("Connected (%1)").arg(portName));
            } else {
                statusLabel->setText(QString("Failed (%1)").arg(portName));
            }
        });

        // thay đổi height offset thông qua hàm applyHeightOffset()
        connect(offsetSlider, &QSlider::valueChanged, this, [this](int val) {
            float newOffset = val / 20.0f;
            offsetSpin->blockSignals(true);
            offsetSpin->setValue(newOffset);
            offsetSpin->blockSignals(false);
            applyHeightOffset(newOffset);
        });

        // slider kết nối với spinbox
        connect(offsetSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
            float newOffset = static_cast<float>(val);
            offsetSlider->blockSignals(true);
            offsetSlider->setValue(static_cast<int>(std::round(newOffset * 20.0f)));
            offsetSlider->blockSignals(false);
            applyHeightOffset(newOffset);
        });

        // nút reset params của sensors
        connect(resetBtn, &QPushButton::clicked, this, [this]() {
            raw_filtered_height = 0.0f;
            filter_height = -1000.00f;
            cur_roll = 0.0f;
            cur_pitch = 0.0f;
            cur_height = offset;
            plane->SetOrigin(0.0, cur_height, 0.0);
            plane->SetNormal(0.0, 1.0, 0.0);
            renderWindow->Render();
        });

        // chuyển độ cao hiện tại thành 0
        connect(calibrateBtn, &QPushButton::clicked, this, [this]() {
            float zeroedOffset = -raw_filtered_height;
            offsetSpin->setValue(zeroedOffset);
        });

        // nút gọi hàm importMultipleModels()
        connect(importMultiBtn, &QPushButton::clicked, this, &SlicerMainWindow::importMultipleModels);

        //xoá các models khỏi lần chạy hiện tại
        connect(clearAllBtn, &QPushButton::clicked, this, [this]() {
            for (auto &obj : sceneObjects) {
                renderer->RemoveActor(obj.actor);
            }
            sceneObjects.clear();

            QLayoutItem *item = nullptr;
            while ((item = objectListLayout->takeAt(0)) != nullptr) {
                if (item->widget()) item->widget()->deleteLater();
                delete item;
            }
            renderWindow->Render();
        });

        auto *timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &SlicerMainWindow::updateFromSerial);
        timer->start(16);
    }

    ~SlicerMainWindow() override {
        serial.closeDevice();
    }

private:
    void refreshSerialPorts() {
        // portCombo là combobox để chọn các cổng phần mềm đọc được
        QString previousPort = portCombo->currentData().toString();
        portCombo->clear();

        // các cổng trong windows có tên là cổng COM<i>
        // tạo biến "probe" có class serialib để kết nối với cổng COM, baudrate 115200

        // trong linux, các cổng usb được hiển thị dưới dạng folder /dev/ttyUSB<i>, sử dụng Qt đọc trực tiếp tín hiệu

        #if defined(_WIN32) || defined(_WIN64)
            for (int i = 1; i <= 32; ++i) {
                QString portName = QString("COM%1").arg(i);
                QString devicePath = QString("\\\\.\\COM%1").arg(i);
                serialib probe;
                if (probe.openDevice(devicePath.toUtf8().constData(), 115200) == 1) {
                    probe.closeDevice();
                    portCombo->addItem(portName, devicePath);
                }
            }
        #else
            QDir devDir("/dev");
            const QStringList entries = devDir.entryList(
                QStringList() << "ttyUSB*" << "ttyACM*",
                QDir::System | QDir::Files,
                QDir::Name
                );
            for (const QString &entry : entries) {
                QString fullPath = "/dev/" + entry;
                portCombo->addItem(fullPath, fullPath);
            }
        #endif

            if (portCombo->count() == 0) {
                portCombo->addItem("No serial ports found", "");
            } else if (!previousPort.isEmpty()) {
                int idx = portCombo->findData(previousPort);
                if (idx >= 0) portCombo->setCurrentIndex(idx);
            }
    }

    // thủ tục thực thi việc thay đổi giá trị height offset
    void applyHeightOffset(float newOffset) {
        offset = newOffset;
        cur_height = raw_filtered_height + offset;
        plane->SetOrigin(0.0, cur_height, 0.0);
        renderWindow->Render();
    }

    void importMultipleModels() {
        QStringList objPaths = QFileDialog::getOpenFileNames(
            this,
            "Select One or More .OBJ Models",
            lastDir,
            "Wavefront OBJ (*.obj)"
            );
        if (objPaths.isEmpty()) return;

        lastDir = QFileInfo(objPaths.first()).absolutePath();

        QStringList missingTextures;
        int loadedCount = 0;

        for (const QString &objPath : objPaths) {
            QFileInfo objInfo(objPath);
            QString expectedPngPath = objInfo.absolutePath() + "/" + objInfo.completeBaseName() + ".png";

            if (!QFileInfo::exists(expectedPngPath)) {
                missingTextures << QString("%1 (missing %2.png)")
                .arg(objInfo.fileName(), objInfo.completeBaseName());
                continue;
            }

            addModelObject(objPath, expectedPngPath);
            loadedCount++;
        }

        if (loadedCount > 0) {
            renderer->ResetCamera();
            renderWindow->Render();
        }

        if (!missingTextures.isEmpty()) {
            QMessageBox::warning(
                this,
                "Missing Matching PNG Texture",
                "Each .obj file must have a .png file with the exact same name in the same folder.\n\nSkipped:\n- " +
                    missingTextures.join("\n- ")
                );
        }
    }

    void addModelObject(const QString &objPath, const QString &pngPath) {
        QFileInfo objInfo(objPath);

        SceneObject obj;
        obj.fileName = objInfo.fileName();

        obj.objReader = vtkSmartPointer<vtkOBJReader>::New();
        obj.objReader->SetFileName(objPath.toUtf8().constData());
        obj.objReader->Update();

        obj.pngReader = vtkSmartPointer<vtkPNGReader>::New();
        obj.pngReader->SetFileName(pngPath.toUtf8().constData());

        obj.texture = vtkSmartPointer<vtkTexture>::New();
        obj.texture->SetInputConnection(obj.pngReader->GetOutputPort());

        obj.clipper = vtkSmartPointer<vtkClipPolyData>::New();
        obj.clipper->SetInputConnection(obj.objReader->GetOutputPort());
        obj.clipper->SetClipFunction(plane);
        obj.clipper->Update();

        obj.mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
        obj.mapper->SetInputConnection(obj.clipper->GetOutputPort());

        obj.actor = vtkSmartPointer<vtkActor>::New();
        obj.actor->SetMapper(obj.mapper);
        obj.actor->SetTexture(obj.texture);

        renderer->AddActor(obj.actor);
        sceneObjects.push_back(obj);

        size_t objIndex = sceneObjects.size() - 1;
        createObjectControlCard(objIndex);
    }

    void createObjectControlCard(size_t index) {
        auto *card = new QGroupBox(objectListContainer);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(6, 6, 6, 6);
        cardLayout->setSpacing(4);

        auto *clipCheck = new QCheckBox(sceneObjects[index].fileName, card);
        clipCheck->setChecked(true);
        clipCheck->setToolTip("Checked: Clip this object | Unchecked: Do not clip");

        auto *unclippedRow = new QHBoxLayout();
        auto *unclippedLabel = new QLabel("When unclipped:", card);
        auto *showRadio = new QRadioButton("Show", card);
        auto *hideRadio = new QRadioButton("Hide", card);
        showRadio->setChecked(true);
        showRadio->setEnabled(false);
        hideRadio->setEnabled(false);

        auto *radioGroup = new QButtonGroup(card);
        radioGroup->addButton(showRadio);
        radioGroup->addButton(hideRadio);

        unclippedRow->addWidget(unclippedLabel);
        unclippedRow->addWidget(showRadio);
        unclippedRow->addWidget(hideRadio);

        cardLayout->addWidget(clipCheck);
        cardLayout->addLayout(unclippedRow);
        objectListLayout->addWidget(card);

        connect(clipCheck, &QCheckBox::toggled, this, [this, index, showRadio, hideRadio](bool checked) {
            if (index >= sceneObjects.size()) return;
            SceneObject &obj = sceneObjects[index];
            obj.isClipped = checked;

            showRadio->setEnabled(!checked);
            hideRadio->setEnabled(!checked);

            if (checked) {
                obj.mapper->SetInputConnection(obj.clipper->GetOutputPort());
                obj.actor->SetVisibility(true);
            } else {
                obj.mapper->SetInputConnection(obj.objReader->GetOutputPort());
                obj.actor->SetVisibility(obj.showWhenUnclipped);
            }
            renderWindow->Render();
        });

        connect(showRadio, &QRadioButton::toggled, this, [this, index](bool showChecked) {
            if (index >= sceneObjects.size()) return;
            SceneObject &obj = sceneObjects[index];
            obj.showWhenUnclipped = showChecked;
            if (!obj.isClipped) {
                obj.actor->SetVisibility(showChecked);
                renderWindow->Render();
            }
        });
    }

    void updateFromSerial() {
        if (!serial.isDeviceOpen()) return;

        if (serial.available() > 0) {
            char raw_data[64];
            int serial_response = serial.readString(raw_data, '\n', 63, 5);

            if (serial_response > 0) {
                if (strcmp(raw_data, "0x0000") == 0) {
                    statusLabel->setText("Status: MPU failed to start");
                } else if (strcmp(raw_data, "0x0001") == 0) {
                    statusLabel->setText("Status: ToF failed to start");
                } else {
                    TransRot transrot;
                    if (String_To_TransRot(raw_data, transrot)) {
                        float tilt_cos = std::cos(transrot.pitch) * std::cos(transrot.roll);
                        tilt_cos = (tilt_cos > 0.01f) ? tilt_cos : 0.01f;
                        
                        if (filter_height == -1000.00f) {
                            filter_height = (transrot.tof+20) * tilt_cos * 0.02f;
                        } else {
                            filter_height += 0.1f * ((transrot.tof+20) * tilt_cos * 0.02f - filter_height);
                        }
                        raw_filtered_height = filter_height;
                        cur_height = raw_filtered_height + offset;
                        cur_roll = transrot.roll;
                        cur_pitch = transrot.pitch;
                        cur_yaw = transrot.yaw;

                        double o[3];
                        o[0] = std::sin(cur_pitch);
                        o[1] = -1*std::cos(cur_roll)*std::cos(cur_pitch);
                        o[2] = std::sin(cur_roll)*std::cos(cur_pitch);

                        plane->SetNormal(o[0],o[1],o[2]);
                        plane->SetOrigin(0.0,cur_height,0.0);
                        renderWindow->Render();
                    }
                }
            }
        }
    }

    QVTKOpenGLNativeWidget *vtkWidget = nullptr;
    QComboBox *portCombo = nullptr;
    QPushButton *connectBtn = nullptr;
    QLabel *statusLabel = nullptr;

    QSlider *offsetSlider = nullptr;
    QDoubleSpinBox *offsetSpin = nullptr;

    QWidget *objectListContainer = nullptr;
    QVBoxLayout *objectListLayout = nullptr;
    QString lastDir = QDir::homePath();

    vtkSmartPointer<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkPlane> plane;
    vtkSmartPointer<vtkOrientationMarkerWidget> axesWidget;

    std::vector<SceneObject> sceneObjects;

    serialib serial;
    float filter_height = -1000.00f;
    float raw_filtered_height = 0.0f;
    float offset = -2.0f;
    float cur_height = -2.0f, cur_roll = 0.0f, cur_pitch = 0.0f, cur_yaw = 0.0f;
};

int main(int argc, char *argv[]) {
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());

    QApplication app(argc, argv);
    SlicerMainWindow window;
    window.show();
    return app.exec();
}
